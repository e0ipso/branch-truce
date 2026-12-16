import { test } from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { macosIdentity } from './semantic-release.js';
import { BACKFILL_MIN_AGE_MS, UsageError, backfillTarget, candidateRevision, deferral, main, neverStarted, verify } from './macos-release.js';

// GitHub decides these in CI only. The tests feed recorded API shapes, a stand-in gh and
// disposable repositories, without touching GitHub.

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..', '..');
const load = (name: string) => createRequire(import.meta.url)('js-yaml').load(readFileSync(join(ROOT, '.github/workflows', name), 'utf8'));
const backfill = load('macos-backfill.yml');
const LABEL = 'Branch Truce for macOS (Apple Silicon)';
const HOUR = 60 * 60 * 1000;
const NOW = Date.parse('2026-12-16T18:00:00Z');
// Image names come from macosIdentity: a literal one would read as a ticket ID to check:tracker-refs.
const dmg = (version: string) => macosIdentity(version).filename;

// The job GitHub records when no runner took it, as run 49816559706 showed.
const unacquired = (name = 'macos / macos') => ({ name, conclusion: 'cancelled', runner_name: '', steps: [] });
const ran = (name: string, conclusion: string, runner = 'GitHub Actions 1000020839') =>
  ({ name, conclusion, runner_name: runner, steps: [{ name: 'Set up job' }] });
const release = (tag: string, fields = {}) => ({ tag_name: tag, published_at: new Date(NOW - 2 * HOUR).toISOString(), assets: [], ...fields });

test('a release defers macOS only when no runner took any macOS job', () => {
  assert.equal(neverStarted(unacquired()), true);
  assert.equal(neverStarted({ ...unacquired(), runner_name: null, steps: undefined }), true);
  assert.equal(deferral([ran('test', 'success'), unacquired(), ran('kde (Fedora 44)', 'success')]), true);
  assert.equal(deferral([unacquired('macos')]), true);
  for (const job of [ran('macos / macos', 'failure'), ran('macos / macos', 'cancelled'), { ...unacquired(), conclusion: 'skipped' },
    { ...unacquired(), conclusion: null }, { ...unacquired(), steps: [{}] }, { ...unacquired(), runner_name: 'GitHub Actions 3' }]) {
    assert.throws(() => deferral([job]), /macOS job ran and did not succeed/, JSON.stringify(job));
  }
  assert.throws(() => deferral([unacquired(), ran('macos / macos', 'failure')]), /did not succeed/, 'one started job is enough to block');
  assert.throws(() => deferral([ran('test', 'success'), unacquired('macos-lookalike')]), /no macOS job/);
  assert.throws(() => deferral([]), /no macOS job/);
});

test('the backfill picks a release without its image and leaves finished and failed ones alone', () => {
  const pick = (input: Partial<Parameters<typeof backfillTarget>[0]>) =>
    backfillTarget({ release: release('v1.12.0'), failedJobs: [], scheduled: false, now: NOW, ...input });
  // The picked tag, or '' when there is a reason instead.
  const picked = (input: Partial<Parameters<typeof backfillTarget>[0]>) => {
    const result = pick(input);
    return 'target' in result ? result.target.tag : '';
  };
  assert.deepEqual(pick({}), { target: { tag: 'v1.12.0', version: '1.12.0' } });
  assert.deepEqual(pick({ release: release('v1.13.0-rc.1') }), { target: { tag: 'v1.13.0-rc.1', version: '1.13.0-rc.1' } });
  const done = release('v1.12.0', { assets: [{ name: 'branch-truce_1.12.0_amd64-ubuntu26.04.deb' }, { name: dmg('1.12.0') }] });
  for (const scheduled of [false, true]) {
    const result = pick({ release: done, scheduled });
    assert.deepEqual(result, { reason: `v1.12.0 already has ${dmg('1.12.0')}` });
  }
  assert.deepEqual(picked({ release: release('v1.12.0', { assets: [{ name: dmg('1.11.0') }] }) }), 'v1.12.0');
  for (const tag of ['1.12.0', 'v1.12', 'release-1', 'v1.12.0;rm']) assert.throws(() => pick({ release: release(tag) }), /is not v<version>/);

  // A schedule waits for the release's own dispatch and stops after a build failed on a runner.
  const fresh = release('v1.12.0', { published_at: new Date(NOW - BACKFILL_MIN_AGE_MS + 1000).toISOString() });
  assert.match(JSON.stringify(pick({ release: fresh, scheduled: true })), /newer than 30 minutes/);
  assert.deepEqual(picked({ release: fresh }), 'v1.12.0', 'a dispatch does not wait');
  assert.match(JSON.stringify(pick({ release: release('v1.12.0', { published_at: null }), scheduled: true })), /not published/);
  const failed = [ran('macos v1.12.0 / macos', 'failure')];
  assert.match(JSON.stringify(pick({ failedJobs: failed, scheduled: true })), /failed on GitHub Actions 1000020839; run the workflow with tag v1\.12\.0/);
  assert.deepEqual(picked({ failedJobs: failed }), 'v1.12.0', 'a dispatch with the tag retries');
  for (const other of [ran('macos v1.11.0 / macos', 'failure'), { ...unacquired('macos v1.12.0 / macos'), conclusion: 'failure' },
    ran('macos v1.12.0 / macos', 'cancelled'), ran('find', 'failure')]) {
    assert.deepEqual(picked({ failedJobs: [other], scheduled: true }), 'v1.12.0', JSON.stringify(other));
  }
});

/** A repository whose tag sits on a semantic-release commit, as @semantic-release/git makes it. */
function tagged(t: { after: (fn: () => void) => void }) {
  const cwd = mkdtempSync(join(tmpdir(), 'branch-truce-macos-release-'));
  t.after(() => rmSync(cwd, { recursive: true, force: true }));
  const git = (...args: string[]) => execFileSync('git', ['-c', 'user.name=Test', '-c', 'user.email=test@example.com',
    '-c', 'commit.gpgsign=false', '-c', 'tag.gpgsign=false', ...args], { cwd, encoding: 'utf8' }).trim();
  git('init', '--quiet', '--initial-branch', 'main');
  git('commit', '--quiet', '--allow-empty', '-m', 'feat: validated change');
  const candidate = git('rev-parse', 'HEAD');
  git('commit', '--quiet', '--allow-empty', '-m', 'chore(release): 1.12.0 [skip ci]');
  git('tag', '-a', '-m', 'v1.12.0', 'v1.12.0');
  git('commit', '--quiet', '--allow-empty', '-m', 'fix: later');
  git('tag', 'v9.9.9');
  return { cwd, git, candidate };
}

test('the backfill builds the revision CI validated, the parent of the release commit', async t => {
  const box = tagged(t);
  const context = { cwd: box.cwd, env: { PATH: process.env.PATH } };
  assert.equal(await candidateRevision({ tag: 'v1.12.0', version: '1.12.0' }, context), box.candidate);
  await assert.rejects(candidateRevision({ tag: 'v1.12.0', version: '1.12.1' }, context), /not on the release commit/);
  await assert.rejects(candidateRevision({ tag: 'v9.9.9', version: '9.9.9' }, context), /"fix: later", not on the release commit/);
});

/** A directory as the macOS job uploads it: the image and its manifest. */
function image(t: { after: (fn: () => void) => void }, version = '1.12.0', revision = 'a'.repeat(40), runId = '77') {
  const dir = mkdtempSync(join(tmpdir(), 'branch-truce-macos-image-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const name = `branch-truce-${version}-arm64.dmg`;
  writeFileSync(join(dir, name), 'signed image bytes');
  const manifest = (fields = {}) => writeFileSync(join(dir, 'macos-dmg.json'), JSON.stringify({
    format: 'macos-dmg', version, architecture: 'arm64', revision, runId, package: name,
    sha256: createHash('sha256').update(readFileSync(join(dir, name))).digest('hex'), ...fields,
  }));
  manifest();
  return { dir, name, manifest };
}

test('the backfill attaches only an image bound to its release, revision and run', t => {
  const box = image(t);
  verify(box.dir, '1.12.0', 'a'.repeat(40), '77');
  for (const [version, revision, runId] of [['1.12.1', 'a'.repeat(40), '77'], ['1.12.0', 'b'.repeat(40), '77'], ['1.12.0', 'a'.repeat(40), '78']]) {
    assert.throws(() => verify(box.dir, version as string, revision as string, runId as string), /Expected|has (revision|runId) /);
  }
  writeFileSync(join(box.dir, box.name), 'tampered');
  assert.throws(() => verify(box.dir, '1.12.0', 'a'.repeat(40), '77'), /macos-dmg\.json has sha256 /);
  box.manifest();
  writeFileSync(join(box.dir, 'extra.log'), 'not released');
  assert.throws(() => verify(box.dir, '1.12.0', 'a'.repeat(40), '77'), /Expected .*found:.*extra\.log/);
});

test('the command line prints outputs for $GITHUB_OUTPUT and rejects bad usage', async t => {
  const box = tagged(t);
  const file = (name: string, content: string) => { writeFileSync(join(box.cwd, name), content); return join(box.cwd, name); };
  const context = { cwd: box.cwd, env: { PATH: process.env.PATH }, now: NOW };
  const jobs = file('jobs.jsonl', [ran('test', 'success'), unacquired()].map(job => JSON.stringify(job)).join('\n') + '\n');
  assert.equal(await main(['deferral', jobs], context), 'deferred=true\n');
  await assert.rejects(main(['deferral', file('ran.jsonl', JSON.stringify(ran('macos / macos', 'failure')))], context), /did not succeed/);
  const none = file('none.jsonl', '');
  assert.equal(await main(['backfill', file('release.json', JSON.stringify(release('v1.12.0'))), none], context),
    `tag=v1.12.0\nversion=1.12.0\nrevision=${box.candidate}\n`);
  const done = file('done.json', JSON.stringify(release('v1.12.0', { assets: [{ name: dmg('1.12.0') }] })));
  assert.equal(await main(['backfill', done, none, '--scheduled'], context), '');
  const shown = image(t, '1.12.0', box.candidate, '77');
  assert.equal(await main(['verify', shown.dir, '1.12.0', box.candidate, '77'], context), '');
  for (const argv of [[], ['deferral'], ['deferral', jobs, 'extra'], ['backfill', done], ['backfill', done, none, '--force'],
    ['verify', shown.dir, '1.12.0'], ['--help']]) {
    await assert.rejects(main(argv, context), UsageError, JSON.stringify(argv));
  }
  const cli = spawnSync(process.execPath, [join(ROOT, 'packaging/ci/macos-release.js'), 'nope'], { encoding: 'utf8' });
  assert.equal(cli.status, 2);
  assert.match(cli.stderr, /^error: usage: /);
});

/** A stand-in gh that answers from FIXTURE files and logs its arguments. */
function stubGh(dir: string) {
  const bin = join(dir, 'bin');
  mkdirSync(bin);
  writeFileSync(join(bin, 'gh'), `#!/usr/bin/env bash
printf '%s\\n' "$*" >> "$FIXTURE/gh.log"
case "$*" in
  "api repos/owner/repo/releases/"*) cat "$FIXTURE/release.json" ;;
  "api repos/owner/repo/actions/workflows/macos-backfill.yml/runs"*) printf '%s\\n' 501 502 ;;
  "api --paginate repos/owner/repo/actions/runs/"*) cat "$FIXTURE/failed-jobs.jsonl" ;;
  "release view"*) cat "$FIXTURE/assets.txt" ;;
  "release upload"*) ;;
  *) exit 64 ;;
esac
`, { mode: 0o755 });
  return bin;
}

const step = (job: string, name: string) => backfill.jobs[job].steps.find((item: any) => item.name === name);

test('the find step reads the dispatched or latest release and earlier failures only on a schedule', t => {
  const box = tagged(t);
  // The step runs node packaging/ci/macos-release.js from the checkout.
  mkdirSync(join(box.cwd, 'packaging/ci'), { recursive: true });
  for (const name of ['macos-release.js', 'semantic-release.js', 'metadata-command.js']) {
    copyFileSync(join(ROOT, 'packaging/ci', name), join(box.cwd, 'packaging/ci', name));
  }
  const fixture = mkdtempSync(join(tmpdir(), 'branch-truce-macos-find-'));
  t.after(() => rmSync(fixture, { recursive: true, force: true }));
  const bin = stubGh(fixture);
  const temp = join(fixture, 'runner-temp');
  mkdirSync(temp);
  writeFileSync(join(fixture, 'release.json'), JSON.stringify(release('v1.12.0', { published_at: '2020-01-01T00:00:00Z' })));
  const find = (event: string, tag: string, failed: object[] = []) => {
    writeFileSync(join(fixture, 'failed-jobs.jsonl'), failed.map(job => `${JSON.stringify(job)}\n`).join(''));
    rmSync(join(fixture, 'gh.log'), { force: true });
    const output = join(fixture, `output-${event}-${tag}`);
    writeFileSync(output, '');
    const result = spawnSync('bash', ['-eo', 'pipefail', '-c', step('find', 'Find the release without a macOS image').run], {
      cwd: box.cwd, encoding: 'utf8', env: { PATH: `${bin}:${process.env.PATH}`, FIXTURE: fixture, RUNNER_TEMP: temp,
        GITHUB_OUTPUT: output, GH_REPO: 'owner/repo', TAG: tag, EVENT: event },
    });
    assert.equal(result.status, 0, result.stderr);
    return { output: readFileSync(output, 'utf8'), gh: readFileSync(join(fixture, 'gh.log'), 'utf8'), stderr: result.stderr };
  };
  const target = `tag=v1.12.0\nversion=1.12.0\nrevision=${box.candidate}\n`;
  const dispatched = find('workflow_dispatch', 'v1.12.0', [ran('macos v1.12.0 / macos', 'failure')]);
  assert.equal(dispatched.output, target);
  assert.equal(dispatched.gh, 'api repos/owner/repo/releases/tags/v1.12.0\n', 'a dispatch reads no earlier failures');
  const scheduled = find('schedule', '');
  assert.equal(scheduled.output, target);
  assert.match(scheduled.gh, /^api repos\/owner\/repo\/releases\/latest\n/);
  assert.match(scheduled.gh, /runs\/501\/jobs\?filter=all/);
  assert.match(scheduled.gh, /runs\/502\/jobs\?filter=all/);
  const stopped = find('schedule', '', [ran('macos v1.12.0 / macos', 'failure')]);
  assert.equal(stopped.output, '');
  assert.match(stopped.stderr, /::notice::Nothing to backfill: an earlier backfill build of v1\.12\.0 failed/);
});

test('the backfill workflow names each build after its tag and lets only the attach job write', () => {
  assert.equal(backfill.jobs.build.name, 'macos ${{ needs.find.outputs.tag }}', 'backfillTarget finds failed builds by this name');
  assert.equal(backfill.jobs.build.uses, './.github/workflows/macos-build.yml');
  assert.deepEqual(backfill.jobs.build.with, { version: '${{ needs.find.outputs.version }}',
    revision: '${{ needs.find.outputs.revision }}', publish: true });
  assert.deepEqual(backfill.jobs.attach.needs, ['find', 'build']);
  assert.equal(backfill.concurrency['cancel-in-progress'], false);
  assert.deepEqual(Object.keys(backfill.on).sort(), ['schedule', 'workflow_dispatch']);
  assert.deepEqual(backfill.permissions, {});
  assert.equal(backfill.jobs.attach.permissions.contents, 'write');
  for (const id of ['find', 'build']) assert.notEqual(backfill.jobs[id].permissions.contents, 'write', `${id} can write`);

});

test('the attach step uploads once, with the label .releaserc.json gives the image', t => {
  const shown = image(t, '1.12.0', 'c'.repeat(40), '88');
  const fixture = mkdtempSync(join(tmpdir(), 'branch-truce-macos-attach-'));
  t.after(() => rmSync(fixture, { recursive: true, force: true }));
  const bin = stubGh(fixture);
  const attach = (assets: string, version = '1.12.0') => {
    writeFileSync(join(fixture, 'assets.txt'), assets);
    rmSync(join(fixture, 'gh.log'), { force: true });
    const result = spawnSync('bash', ['-eo', 'pipefail', '-c', step('attach', 'Attach the disk image').run], {
      cwd: ROOT, encoding: 'utf8', env: { PATH: `${bin}:${process.env.PATH}`, FIXTURE: fixture, DIR: shown.dir,
        GH_REPO: 'owner/repo', TAG: `v${version}`, VERSION: version, REVISION: 'c'.repeat(40), RUN_ID: '88' },
    });
    const gh = existsSync(join(fixture, 'gh.log')) ? readFileSync(join(fixture, 'gh.log'), 'utf8') : '';
    return { result, gh };
  };
  const uploaded = attach('branch-truce_1.12.0_amd64-ubuntu26.04.deb\n');
  assert.equal(uploaded.result.status, 0, uploaded.result.stderr);
  assert.equal(uploaded.gh, `release view v1.12.0 --json assets --jq .assets[].name\nrelease upload v1.12.0 ${shown.dir}/${shown.name}#${LABEL}\n`);
  const present = attach(`branch-truce_1.12.0_amd64-ubuntu26.04.deb\n${shown.name}\n`);
  assert.equal(present.result.status, 0, present.result.stderr);
  assert.doesNotMatch(present.gh, /release upload/, 'an image already on the release is not replaced');
  assert.match(present.result.stdout, /::notice::v1\.12\.0 already has/);
  const wrong = attach('', '1.12.1');
  assert.notEqual(wrong.result.status, 0);
  assert.equal(wrong.gh, '', 'nothing is uploaded when verify fails');
  const config = JSON.parse(readFileSync(join(ROOT, '.releaserc.json'), 'utf8'));
  const github = config.plugins.find((entry: unknown) => Array.isArray(entry) && entry[0] === '@semantic-release/github');
  assert.equal(github[1].assets.find((asset: { path: string }) => asset.path.endsWith('-arm64.dmg')).label, LABEL);
});
