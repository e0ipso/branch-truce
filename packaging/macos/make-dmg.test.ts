import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

// make-dmg.sh signs only on macOS, so these tests source it with stand-ins for security, codesign,
// spctl, xcrun, hdiutil, ditto and uuidgen. Each stand-in logs its arguments, and FAIL_TOOL makes
// the named one fail.

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..', '..');
const SCRIPT = join(ROOT, 'packaging/macos/make-dmg.sh');
const WORKFLOWS = join(ROOT, '.github/workflows');
const load = (name: string) => createRequire(import.meta.url)('js-yaml').load(readFileSync(join(WORKFLOWS, name), 'utf8'));
const workflows: Record<string, any> = Object.fromEntries(readdirSync(WORKFLOWS).map(name => [name, load(name)]));
const macos = workflows['macos-build.yml'].jobs.macos;
const dmgStep = macos.steps.find((step: any) => step.name === 'Make and check the disk image');

const SECRETS = {
  APPLE_CERTIFICATE_P12_BASE64: Buffer.from('controlled certificate').toString('base64'),
  APPLE_CERTIFICATE_PASSWORD: 'certificate-password-value',
  APPLE_SIGNING_IDENTITY: 'Developer ID Application: Example (TEAM123456)',
  APPLE_ID: 'apple-id-value',
  APPLE_TEAM_ID: 'TEAM123456',
  APPLE_APP_SPECIFIC_PASSWORD: 'app-specific-password-value',
};
const PUBLIC_VALUES = ['APPLE_SIGNING_IDENTITY', 'APPLE_TEAM_ID'];
const PRIVATE_VALUES = ['APPLE_CERTIFICATE_PASSWORD', 'APPLE_ID', 'APPLE_APP_SPECIFIC_PASSWORD'] as const;

const log = 'printf \'%s %s\\n\' "${0##*/}" "$*" >> "$FIXTURE/tools.log"';
const failWhen = (tool: string) => `[ "\${FAIL_TOOL-}" != ${tool} ] || exit 1`;
const STUBS: Record<string, string> = {
  security: `${log}
if [ "$1" = import ]; then cp "$2" "$FIXTURE/imported.p12"; fi
if [ "$1" = list-keychains ] && [ "$#" -eq 3 ]; then echo '    "/fixture/login.keychain-db"'; fi
[ "\${FAIL_TOOL-}" != "security-$1" ] || exit 1`,
  codesign: `${log}\n${failWhen('codesign')}`,
  spctl: `${log}\n${failWhen('spctl')}`,
  xcrun: `${log}\n[ "\${FAIL_TOOL-}" != "$1-$2" ] || exit 1`,
  hdiutil: `${log}\n: > "\${@: -1}"`,
  ditto: 'cp -R "$1" "$2"',
  uuidgen: 'echo keychain-password',
};

function fixture(t: { after: (fn: () => void) => void }) {
  const root = mkdtempSync(join(tmpdir(), 'branch-truce-make-dmg-'));
  t.after(() => rmSync(root, { recursive: true, force: true }));
  mkdirSync(join(root, 'bin'));
  for (const [tool, body] of Object.entries(STUBS)) {
    writeFileSync(join(root, 'bin', tool), `#!/usr/bin/env bash\nset -e\n${body}\n`, { mode: 0o700 });
  }
  mkdirSync(join(root, 'Branch Truce.app/Contents'), { recursive: true });
  mkdirSync(join(root, 'craft'));
  const run = (script: string, env: Record<string, string>) => spawnSync('bash', ['-c', script, 'make-dmg', SCRIPT, root], {
    env: { PATH: `${root}/bin:/usr/bin:/bin`, LC_ALL: 'C', TMPDIR: root, FIXTURE: root, ...env }, encoding: 'utf8',
  });
  const tools = () => (existsSync(join(root, 'tools.log')) ? readFileSync(join(root, 'tools.log'), 'utf8') : '');
  return { root, run, tools };
}

const SIGN = 'source "$1"; sign_and_notarize "$2/Branch Truce.app" "$2/out.dmg"';

test('the macOS job gets the signing environment only when it publishes, and maps every Apple value', () => {
  assert.equal(macos.environment, "${{ inputs.publish && 'macos-signing' || '' }}");
  // A called workflow gets an environment secret only when its caller passes it, so macos-build.yml
  // declares the private Apple values and each caller passes exactly those, by name.
  const privateSecrets = Object.keys(SECRETS).filter((name) => !PUBLIC_VALUES.includes(name)).sort();
  const declared = workflows['macos-build.yml'].on.workflow_call.secrets;
  assert.deepEqual(Object.keys(declared).sort(), privateSecrets);
  for (const name of privateSecrets) assert.equal(declared[name].required, false, `${name} is optional for unpublished runs`);
  const callers: string[] = [];
  for (const [file, workflow] of Object.entries(workflows)) {
    for (const [id, job] of Object.entries<any>(workflow.jobs)) {
      if (job === macos) continue;
      assert.equal(job.environment, undefined, `${file} ${id} has no environment`);
      if (job.uses === './.github/workflows/macos-build.yml') {
        callers.push(`${file} ${id}`);
        assert.deepEqual(job.secrets, Object.fromEntries(privateSecrets.map((name) => [name, `\${{ secrets.${name} }}`])),
          `${file} ${id} passes exactly the private Apple secrets`);
        continue;
      }
      assert.equal(job.secrets, undefined, `${file} ${id} passes no secrets`);
      assert.doesNotMatch(JSON.stringify(job), /(secrets|vars)\.APPLE_/, `${file} ${id} reads no Apple value`);
    }
  }
  assert.deepEqual(callers.sort(), ['ci.yml macos', 'macos-backfill.yml build']);
  // CI signs only what it publishes; the backfill builds only release images.
  assert.equal(workflows['ci.yml'].jobs.macos.with.publish, "${{ needs.select.outputs.publish == 'true' }}");
  assert.equal(workflows['macos-backfill.yml'].jobs.build.with.publish, true);
  const others = macos.steps.filter((step: any) => step !== dmgStep);
  assert.doesNotMatch(JSON.stringify(others), /(secrets|vars)\.APPLE_/, 'only the image step reads Apple values');
  const apple = Object.keys(dmgStep.env).filter((name) => name.startsWith('APPLE_'));
  assert.deepEqual(apple.sort(), Object.keys(SECRETS).sort());
  for (const name of apple) {
    assert.equal(dmgStep.env[name], `\${{ ${PUBLIC_VALUES.includes(name) ? 'vars' : 'secrets'}.${name} }}`);
  }
  assert.equal(dmgStep.env.PUBLISH, '${{ inputs.publish }}');
  assert.doesNotMatch(dmgStep.run, /\$\{\{/);
});

test('the image step requires signing exactly when the run publishes', (t) => {
  const { root } = fixture(t);
  mkdirSync(join(root, 'packaging/macos'), { recursive: true });
  writeFileSync(join(root, 'packaging/macos/make-dmg.sh'), '#!/usr/bin/env bash\nprintf \'%s\\n\' "$@" > "$FIXTURE/args"\necho "$FIXTURE/out.dmg"\n', { mode: 0o700 });
  for (const publish of ['true', 'false']) {
    const output = join(root, `output-${publish}`);
    const result = spawnSync('bash', ['-euo', 'pipefail', '-c', dmgStep.run], {
      cwd: root, encoding: 'utf8',
      env: { PATH: '/usr/bin:/bin', FIXTURE: root, RUNNER_TEMP: root, GITHUB_OUTPUT: output, VERSION: '1.2.3', PUBLISH: publish },
    });
    assert.equal(result.status, 0, result.stderr);
    const args = readFileSync(join(root, 'args'), 'utf8').trim().split('\n');
    assert.equal(args.includes('--require-signing'), publish === 'true', `publish=${publish}`);
    assert.equal(readFileSync(output, 'utf8'), `file=${root}/out.dmg\n`);
  }
});

test('without every Apple value the image is not signed, unless signing is required', (t) => {
  const { root, run, tools } = fixture(t);
  const partial = { ...SECRETS, APPLE_TEAM_ID: '', APPLE_ID: '' };
  const skipped = run(SIGN, partial);
  assert.equal(skipped.status, 0, skipped.stderr);
  assert.match(skipped.stderr, /Signing skipped/);
  assert.equal(tools(), '');

  const required = run('"$1" --app "$2/Branch Truce.app" --craft-root "$2/craft" --out-dir "$2/out" --require-signing', partial);
  assert.equal(required.status, 1);
  assert.match(required.stderr, /signing is required, but these values are not set: APPLE_ID APPLE_TEAM_ID$/m);
  for (const name of PRIVATE_VALUES) assert.ok(!required.stderr.includes(SECRETS[name]), `${name} stays out of the log`);
  assert.equal(tools(), '');
  assert.equal(existsSync(join(root, 'out')), false, 'nothing is made');
});

test('signs, notarizes, staples and checks the image, then removes the keychain and certificate', (t) => {
  const { root, run, tools } = fixture(t);
  const result = run(SIGN, SECRETS);
  assert.equal(result.status, 0, result.stderr);
  assert.match(result.stderr, /ok: signed, notarized and stapled/);
  assert.equal(readFileSync(join(root, 'imported.p12'), 'utf8'), 'controlled certificate');
  for (const name of PRIVATE_VALUES) {
    assert.ok(!result.stdout.includes(SECRETS[name]) && !result.stderr.includes(SECRETS[name]), `${name} is never printed`);
  }
  const calls = tools().trim().split('\n');
  const keychain = calls.find((call) => call.startsWith('security create-keychain'))!.split(' ').at(-1)!;
  assert.match(keychain, /signing\.keychain-db$/);
  const at = (prefix: string) => {
    const index = calls.findIndex((call) => call.startsWith(prefix));
    assert.ok(index >= 0, `${prefix} ran`);
    return index;
  };
  const order = [
    'security create-keychain', 'security import', 'security set-key-partition-list -S apple-tool:,apple:,codesign:',
    'codesign --deep --force --options runtime', 'hdiutil create', 'codesign --force --timestamp',
    'xcrun notarytool submit', 'xcrun stapler staple', 'codesign --verify --strict',
    'spctl --assess --type open', 'xcrun stapler validate',
  ].map(at);
  assert.deepEqual(order, [...order].sort((a, b) => a - b));
  assert.ok(calls.includes(`security import ${dirname(keychain)}/certificate.p12 -k ${keychain} -f pkcs12 -P ${SECRETS.APPLE_CERTIFICATE_PASSWORD} -T /usr/bin/codesign`));
  assert.ok(calls.some((call) => call.includes(`--apple-id ${SECRETS.APPLE_ID} --team-id ${SECRETS.APPLE_TEAM_ID} --password ${SECRETS.APPLE_APP_SPECIFIC_PASSWORD}`)));
  assert.equal(calls.at(-2), 'security list-keychains -d user -s /fixture/login.keychain-db', 'the search list is restored');
  assert.equal(calls.at(-1), `security delete-keychain ${keychain}`);
  assert.equal(existsSync(dirname(keychain)), false, 'the work directory with the certificate is removed');
});

for (const tool of ['security-import', 'notarytool-submit', 'spctl', 'stapler-validate']) {
  test(`a failed ${tool} fails the image and still removes the keychain and certificate`, (t) => {
    const { run, tools } = fixture(t);
    const result = run(SIGN, { ...SECRETS, FAIL_TOOL: tool });
    assert.equal(result.status, 1);
    const calls = tools().trim().split('\n');
    const keychain = calls.find((call) => call.startsWith('security create-keychain'))!.split(' ').at(-1)!;
    assert.equal(calls.at(-1), `security delete-keychain ${keychain}`);
    assert.equal(existsSync(dirname(keychain)), false);
  });
}
