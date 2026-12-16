/**
 * Publishes only the packages validated by this workflow run: one native
 * package per row of packaging/formats.tsv, plus the macOS .dmg. verifyRelease checks candidates before any
 * prepare hook can edit release metadata. prepare repeats the gate before
 * @semantic-release/git pushes. A dry analysis validates packageable versions
 * without requiring artifacts. Every package identity comes from
 * packaging/scripts/package-info.sh, and every package's own metadata is read
 * by packaging/scripts/package-identity.sh, as the builders do. Linux cannot
 * read the .dmg's Info.plist, so its digest and manifest are its gate.
 *
 * BRANCH_TRUCE_MACOS_DEFERRED=true releases the native packages without the
 * .dmg. CI sets it only when no macOS runner picked up the macOS job, and
 * .github/workflows/macos-backfill.yml then attaches the image to the release.
 */
import { run } from './metadata-command.js';
import { createHash } from 'node:crypto';
import { lstatSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';

const OUTPUT_DIR = 'dist/kde';

/**
 * The part of semantic-release's plugin context this plugin reads.
 * @typedef {object} Context
 * @property {string} cwd the checkout being released
 * @property {Record<string, string | undefined>} env
 * @property {{ version: string }} nextRelease
 * @property {AbortSignal} [signal]
 * @property {{ dryRun?: boolean }} [options]
 * @property {{ log: (...args: unknown[]) => void }} logger
 *
 * One format's identity, as packaging/scripts/package-info.sh prints it.
 * @typedef {object} Identity
 * @property {string} format
 * @property {string} version
 * @property {string} nativeVersion
 * @property {string} filename
 * @property {string} architecture
 *
 * The macOS image's identity. The image is
 * dist/kde/branch-truce-<version>-arm64.dmg.
 * @typedef {object} MacosIdentity
 * @property {'macos-dmg'} format
 * @property {string} version
 * @property {'arm64'} architecture
 * @property {string} filename
 *
 * dist/kde/macos-dmg.json, written by the macOS CI job next to the image.
 * Every field is required and compared with ===.
 * @typedef {object} MacosManifest
 * @property {'macos-dmg'} format
 * @property {string} version the release version, as nextRelease.version
 * @property {'arm64'} architecture
 * @property {string} revision the full commit SHA the image was built from
 * @property {string} runId the workflow run id (BRANCH_TRUCE_KDE_RELEASE_RUN_ID)
 * @property {string} package the image file name, without a directory
 * @property {string} sha256 the image's lowercase hex SHA-256 digest
 */

export const MACOS_MANIFEST = 'macos-dmg.json';

/**
 * @param {string} version
 * @returns {MacosIdentity}
 */
export function macosIdentity(version) {
  return { format: 'macos-dmg', version, architecture: 'arm64', filename: `branch-truce-${version}-arm64.dmg` };
}

/**
 * @param {string} version
 * @param {Context} context
 * @returns {Promise<Identity[]>}
 */
async function identities(version, context) {
  const info = [];
  for (const format of (await run('packaging/scripts/formats.sh', ['ids'], context)).split('\n').filter(Boolean)) {
    info.push(JSON.parse(await run('packaging/scripts/package-info.sh', ['--format', format, '--version', version], context)));
  }
  return info;
}

/**
 * Whether this release goes out without the macOS image. Only 'true' defers it;
 * an empty or 'false' value requires it, and any other value is an error.
 * @param {Record<string, string | undefined>} env
 */
export function macosDeferred(env) {
  const value = env.BRANCH_TRUCE_MACOS_DEFERRED ?? '';
  if (!['', 'false', 'true'].includes(value)) {
    throw new Error(`BRANCH_TRUCE_MACOS_DEFERRED must be true, false or empty, not ${JSON.stringify(value)}`);
  }
  return value === 'true';
}

/** @param {Context} context */
function checkCandidateVersion({ env, nextRelease }) {
  const expected = env.BRANCH_TRUCE_KDE_RELEASE_VERSION;
  if (expected && expected !== nextRelease.version) {
    throw new Error(`The KDE packages were built for ${expected}, but the next release is ${nextRelease.version}`);
  }
}

/**
 * @param {string} file
 * @param {Identity} info
 * @param {Context} context
 */
async function checkMetadata(file, info, context) {
  try {
    await run('packaging/scripts/package-identity.sh', ['--format', info.format, '--version', info.version, file], context);
  } catch (error) {
    throw new Error(`${info.filename} native metadata does not match ${info.format} ${info.version}: ${errorMessage(error)}`);
  }
}

/** @param {unknown} error */
function errorMessage(error) {
  return error instanceof Error ? error.message : String(error);
}

/**
 * Checks that a manifest has exactly the wanted values and that the digest
 * in want matches the package bytes.
 * @param {string} output
 * @param {string} manifestFile
 * @param {Record<string, string>} want
 * @param {string} [label] the directory name for messages
 */
function checkManifest(output, manifestFile, want, label = OUTPUT_DIR) {
  let manifest;
  try { manifest = JSON.parse(readFileSync(join(output, manifestFile), 'utf8')); }
  catch (error) { throw new Error(`${label}/${manifestFile} is not valid JSON: ${errorMessage(error)}`); }
  for (const [key, value] of Object.entries(want)) {
    if (manifest?.[key] !== value) {
      throw new Error(`${label}/${manifestFile} has ${key} ${JSON.stringify(manifest?.[key])}, expected ${JSON.stringify(value)}`);
    }
  }
}

/**
 * Checks that OUTPUT holds exactly the EXPECTED names, each a regular file.
 * @param {string} output
 * @param {string[]} expected
 * @param {string} [label] the directory name for messages
 */
export function checkFiles(output, expected, label = OUTPUT_DIR) {
  /** @type {string[]} */
  let files = [];
  try { files = readdirSync(output).sort(); }
  catch (error) { if (/** @type {NodeJS.ErrnoException} */ (error).code !== 'ENOENT') throw error; }
  if (files.length !== expected.length || !expected.every(name => files.includes(name))) {
    throw new Error(`Expected ${expected.join(', ')} in ${label}, found: ${files.join(', ') || 'nothing'}`);
  }
  for (const name of expected) {
    if (!lstatSync(join(output, name)).isFile()) throw new Error(`${label}/${name} must be a regular file`);
  }
}

/**
 * Checks the macOS image in OUTPUT against its manifest: this version, built
 * from REVISION in workflow run RUN_ID, with the recorded digest.
 * @param {string} output
 * @param {string} version
 * @param {string} revision
 * @param {string} runId
 * @param {string} [label] the directory name for messages
 */
export function checkMacosImage(output, version, revision, runId, label = OUTPUT_DIR) {
  const macos = macosIdentity(version);
  checkManifest(output, MACOS_MANIFEST, { format: macos.format, version: macos.version,
    architecture: macos.architecture, revision, runId, package: macos.filename, sha256: digest(join(output, macos.filename)) }, label);
}

/** @param {string} file */
function digest(file) {
  return createHash('sha256').update(readFileSync(file)).digest('hex');
}

/**
 * @param {Context} context
 * @param {Identity[]} info
 */
async function validateArtifacts(context, info) {
  const { cwd, env, nextRelease, logger } = context;
  checkCandidateVersion(context);
  if (!env.BRANCH_TRUCE_KDE_RELEASE_VERSION) throw new Error('Candidate build version is required');
  const revision = await run('git', ['rev-parse', 'HEAD'], context);
  if (env.BRANCH_TRUCE_KDE_RELEASE_REVISION !== revision) {
    throw new Error(`Candidate revision ${env.BRANCH_TRUCE_KDE_RELEASE_REVISION} does not match checked out revision ${revision}`);
  }
  const runId = env.BRANCH_TRUCE_KDE_RELEASE_RUN_ID;
  if (!runId) throw new Error('Candidate workflow runId is required');
  const output = join(cwd, OUTPUT_DIR);
  const deferred = macosDeferred(env);
  const macos = macosIdentity(nextRelease.version);
  const released = [...info.map(item => item.filename), ...(deferred ? [] : [macos.filename])];
  checkFiles(output, [...info.flatMap(item => [item.filename, `kde-${item.format}.json`]),
    ...(deferred ? [] : [macos.filename, MACOS_MANIFEST])]);
  for (const item of info) {
    const file = join(output, item.filename);
    checkManifest(output, `kde-${item.format}.json`, { format: item.format, version: nextRelease.version,
      nativeVersion: item.nativeVersion, architecture: item.architecture, revision, runId, package: item.filename,
      sha256: digest(file) });
    await checkMetadata(file, item, context);
  }
  if (deferred) logger.log('No macOS runner took the macOS job, so %s follows from the macOS backfill workflow', macos.filename);
  else checkMacosImage(output, nextRelease.version, revision, runId);
  logger.log('Releasing %s, built and checked from %s in run %s', released.join(', '), revision, runId);
}

/**
 * semantic-release's verifyRelease step.
 * @param {object} pluginConfig
 * @param {Context} context
 */
export async function verifyRelease(pluginConfig, context) {
  checkCandidateVersion(context);
  const info = await identities(context.nextRelease.version, context);
  if (!context.options?.dryRun || context.env.BRANCH_TRUCE_KDE_RELEASE_VERSION) await validateArtifacts(context, info);
  else context.logger.log('Native packages and the macOS image accept version %s', context.nextRelease.version);
}

/**
 * semantic-release's prepare step.
 * @param {object} pluginConfig
 * @param {Context} context
 */
export async function prepare(pluginConfig, context) {
  checkCandidateVersion(context);
  await validateArtifacts(context, await identities(context.nextRelease.version, context));
}
