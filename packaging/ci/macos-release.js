/**
 * Lets a release go out when no macOS runner took the macOS job, and finds the
 * release that still needs its macOS image.
 *
 *   node packaging/ci/macos-release.js deferral JOBS.jsonl
 *   node packaging/ci/macos-release.js backfill RELEASE.json FAILED_JOBS.jsonl [--scheduled]
 *   node packaging/ci/macos-release.js verify DIR VERSION REVISION RUN_ID
 *
 * deferral reads the jobs of this run attempt, one GitHub API job object per
 * line. It prints deferred=true when every macOS job was cancelled before a
 * runner took it, and fails for any other macOS result, so a macOS build or
 * test failure still blocks the release.
 *
 * backfill reads a GitHub API release object and the jobs of earlier failed
 * backfill runs. When the release has no macOS image it prints tag=, version=
 * and revision= lines for $GITHUB_OUTPUT; otherwise it prints nothing and says
 * why on stderr. The revision is the one CI validated: the parent of the
 * release commit that semantic-release tagged. --scheduled skips releases
 * newer than BACKFILL_MIN_AGE_MS, whose own CI run dispatches the backfill,
 * and releases whose image an earlier backfill failed to build on a runner.
 * Dispatch the workflow with the tag to retry those.
 *
 * verify checks that DIR holds only the image and its manifest, and that the
 * manifest binds them to VERSION, REVISION and RUN_ID.
 *
 * Diagnostics go to stderr: usage errors exit 2, failed checks exit 1.
 */
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { run } from './metadata-command.js';
import { MACOS_MANIFEST, checkFiles, checkMacosImage, macosIdentity } from './semantic-release.js';

const USAGE = 'usage: node packaging/ci/macos-release.js deferral JOBS.jsonl\n'
  + '       node packaging/ci/macos-release.js backfill RELEASE.json FAILED_JOBS.jsonl [--scheduled]\n'
  + '       node packaging/ci/macos-release.js verify DIR VERSION REVISION RUN_ID';

/** A release younger than this gets its backfill from its own CI run. */
export const BACKFILL_MIN_AGE_MS = 30 * 60 * 1000;

/** A bad invocation, reported with exit status 2. */
export class UsageError extends Error {}

/**
 * The fields of a GitHub API job object that these checks read.
 * @typedef {object} Job
 * @property {string} name
 * @property {string | null} conclusion
 * @property {string | null} [runner_name]
 * @property {unknown[]} [steps]
 *
 * The fields of a GitHub API release object that these checks read.
 * @typedef {object} Release
 * @property {string} tag_name
 * @property {string | null} [published_at]
 * @property {{ name: string }[]} assets
 *
 * @typedef {object} Target
 * @property {string} tag
 * @property {string} version
 */

/**
 * Whether JOB is the macOS job of ci.yml, or the job it calls in
 * macos-build.yml, which GitHub names "macos / <job>".
 * @param {Job} job
 */
function isMacos(job) {
  return job.name === 'macos' || job.name.startsWith('macos / ');
}

/**
 * Whether GitHub cancelled JOB before any runner took it.
 * @param {Job} job
 */
export function neverStarted(job) {
  return job.conclusion === 'cancelled' && !job.runner_name && (job.steps ?? []).length === 0;
}

/**
 * Whether the release can go out without its macOS image: true when every
 * macOS job in JOBS never started. Throws for any other macOS result.
 * @param {Job[]} jobs
 * @returns {true}
 */
export function deferral(jobs) {
  const macos = jobs.filter(isMacos);
  if (macos.length === 0) throw new Error('This run attempt has no macOS job');
  const started = macos.filter(job => !neverStarted(job));
  if (started.length > 0) {
    const states = started.map(job => `${job.name}: ${job.conclusion ?? 'unfinished'} on ${job.runner_name || 'no runner'}`);
    throw new Error(`The macOS job ran and did not succeed, so the release needs it (${states.join('; ')})`);
  }
  return true;
}

/**
 * The release version of a tag made by tagFormat v${version}, or '' for
 * another tag.
 * @param {string} tag
 */
function tagVersion(tag) {
  const match = /^v(\d+\.\d+\.\d+(?:-[0-9A-Za-z.]+)?)$/.exec(tag);
  return match?.[1] ?? '';
}

/**
 * The release that still needs its macOS image, or a reason why there is none.
 * @param {object} input
 * @param {Release} input.release
 * @param {Job[]} input.failedJobs jobs of earlier failed backfill runs
 * @param {boolean} input.scheduled whether a schedule, not a person or a release, started this run
 * @param {number} input.now milliseconds since the epoch
 * @returns {{ target: Target } | { reason: string }}
 */
export function backfillTarget({ release, failedJobs, scheduled, now }) {
  const tag = release.tag_name;
  const version = tagVersion(tag);
  if (!version) throw new Error(`Release tag ${JSON.stringify(tag)} is not v<version>`);
  const image = macosIdentity(version).filename;
  if (release.assets.some(asset => asset.name === image)) return { reason: `${tag} already has ${image}` };
  if (scheduled) {
    const published = Date.parse(release.published_at ?? '');
    if (!Number.isFinite(published)) return { reason: `${tag} is not published yet` };
    if (now - published < BACKFILL_MIN_AGE_MS) return { reason: `${tag} is newer than 30 minutes; its CI run starts its own backfill` };
    const failed = failedJobs.find(job => job.name.startsWith(`macos ${tag} / `) && job.conclusion === 'failure' && job.runner_name);
    if (failed) return { reason: `an earlier backfill build of ${tag} failed on ${failed.runner_name}; run the workflow with tag ${tag} to retry` };
  }
  return { target: { tag, version } };
}

/**
 * The revision CI validated for a release: the parent of the commit that
 * semantic-release made for VERSION and tagged TAG.
 * @param {Target} target
 * @param {{ cwd: string, env: NodeJS.ProcessEnv }} context
 * @param {typeof run} [command]
 */
export async function candidateRevision({ tag, version }, context, command = run) {
  const subject = await command('git', ['log', '-1', '--format=%s', `${tag}^{commit}`], context);
  const expected = `chore(release): ${version} [skip ci]`;
  if (subject !== expected) throw new Error(`${tag} is on "${subject}", not on the release commit "${expected}"`);
  return command('git', ['rev-parse', `${tag}^{commit}^1`], context);
}

/**
 * Checks that DIR holds only the macOS image of VERSION and its manifest, made
 * from REVISION in workflow run RUN_ID.
 * @param {string} dir
 * @param {string} version
 * @param {string} revision
 * @param {string} runId
 */
export function verify(dir, version, revision, runId) {
  checkFiles(dir, [macosIdentity(version).filename, MACOS_MANIFEST], dir);
  checkMacosImage(dir, version, revision, runId, dir);
}

/**
 * GitHub API objects, one JSON value per line, as gh api --jq '.jobs[]' prints them.
 * @param {string} file
 * @returns {Job[]}
 */
function readLines(file) {
  return readFileSync(file, 'utf8').split('\n').filter(line => line.trim()).map(line => JSON.parse(line));
}

/**
 * @param {string[]} argv
 * @param {{ cwd: string, env: NodeJS.ProcessEnv, now?: number }} context
 * @param {typeof run} [command]
 * @returns {Promise<string>} what to print on stdout
 */
export async function main(argv, { cwd, env, now = Date.now() }, command = run) {
  const [mode, ...args] = argv;
  if (mode === 'deferral' && args.length === 1) {
    deferral(readLines(/** @type {string} */ (args[0])));
    return 'deferred=true\n';
  }
  if (mode === 'backfill' && (args.length === 2 || (args.length === 3 && args[2] === '--scheduled'))) {
    const release = JSON.parse(readFileSync(/** @type {string} */ (args[0]), 'utf8'));
    const result = backfillTarget({ release, failedJobs: readLines(/** @type {string} */ (args[1])), scheduled: args.length === 3, now });
    if ('reason' in result) {
      process.stderr.write(`::notice::Nothing to backfill: ${result.reason}\n`);
      return '';
    }
    const { tag, version } = result.target;
    const revision = await candidateRevision(result.target, { cwd, env }, command);
    return `tag=${tag}\nversion=${version}\nrevision=${revision}\n`;
  }
  if (mode === 'verify' && args.length === 4) {
    const [dir, version, revision, runId] = /** @type {[string, string, string, string]} */ (args);
    verify(dir, version, revision, runId);
    return '';
  }
  throw new UsageError(USAGE);
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  main(process.argv.slice(2), { cwd: process.cwd(), env: process.env }).then(output => process.stdout.write(output), error => {
    process.stderr.write(`error: ${error instanceof Error ? error.message : String(error)}\n`);
    if (process.exitCode !== 130 && process.exitCode !== 143) process.exitCode = error instanceof UsageError ? 2 : 1;
  });
}
