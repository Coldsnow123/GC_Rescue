'use strict';
// Resolve configured CMake artifacts without guessing filenames or scanning unrelated projects.
const fs = require('node:fs');
const path = require('node:path');
function readJson(file) { return JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, '')); }
function canonical(file) {
  let p = path.resolve(file);
  try { p = fs.realpathSync.native(p); } catch { /* Configured outputs may not exist yet. */ }
  return process.platform === 'win32' ? p.toLowerCase() : p;
}
function samePath(a, b) { return canonical(a) === canonical(b); }
function readReply(replyDir, name) {
  if (typeof name !== 'string' || path.basename(name) !== name || !name.endsWith('.json')) {
    throw new Error('Invalid CMake File API reply filename');
  }
  return readJson(path.join(replyDir, name));
}
function cachedValue(buildDir, key) {
  try {
    const text = fs.readFileSync(path.join(buildDir, 'CMakeCache.txt'), 'utf8');
    return new RegExp('^' + key + ':[^=]+=(.*)$', 'm').exec(text)?.[1].trim();
  } catch { return undefined; }
}
function mapFromLink(target, buildDir) {
  const flags = (target.link?.commandFragments || []).map(x => x.fragment).join(' ');
  // Tokenize without executing a shell, preserving spaces inside quoted paths.
  const tokens = [];
  let word = '', quote = '';
  for (const ch of flags) {
    if (ch === '"' || ch === "'") {
      if (quote === ch) quote = '';
      else if (!quote) quote = ch;
      else word += ch;
    } else if (/\s/.test(ch) && !quote) {
      if (word) { tokens.push(word); word = ''; }
    } else word += ch;
  }
  if (word) tokens.push(word);
  const linkerArgs = tokens.flatMap(token => token.startsWith('-Wl,') ? token.slice(4).split(',') : [token]);
  for (let i = 0; i < linkerArgs.length; i++) {
    const token = linkerArgs[i];
    const match = /^-Map=(.+)$/.exec(token);
    let file = match?.[1];
    if (token === '-Map') file = linkerArgs[i + 1] === '-Xlinker' ? linkerArgs[i + 2] : linkerArgs[i + 1];
    if (file && !file.startsWith('-')) return path.resolve(buildDir, file);
  }
  return undefined;
}
function discoverBuildDirectory(buildDir, options = {}) {
  const replyDir = path.join(buildDir, '.cmake', 'api', 'v1', 'reply');
  if (!fs.existsSync(replyDir)) return null;
  const indexes = fs.readdirSync(replyDir).filter(x => /^index-.*\.json$/.test(x)).sort().reverse();
  if (!indexes.length) return null;
  const index = readReply(replyDir, indexes[0]);
  const ref = index.objects?.find(x => x.kind === 'codemodel' && x.version?.major === 2);
  if (!ref) return null;
  const model = readReply(replyDir, ref.jsonFile);
  if (!model.paths?.build || !samePath(model.paths.build, buildDir)) {
    throw new Error('CMake build directory moved; configure the active preset again');
  }
  if (options.sourceDir && (!fs.existsSync(options.sourceDir) || !model.paths?.source || !samePath(model.paths.source, options.sourceDir))) {
    throw new Error('CMake cache belongs to a different source directory; configure again');
  }
  const allConfigs = model.configurations || [];
  const configuration = options.configuration || cachedValue(buildDir, 'CMAKE_BUILD_TYPE');
  let configs = allConfigs;
  if (configuration) {
    configs = allConfigs.filter(c => c.name === configuration);
    if (!configs.length && allConfigs.length === 1 && allConfigs[0].name === '') configs = allConfigs;
    if (!configs.length) throw new Error('Active CMake configuration is absent from codemodel');
  } else if (allConfigs.length > 1) {
    throw new Error('Select an active build configuration before analyzing multiple configurations');
  }
  const artifacts = [], seen = new Set();
  for (const config of configs) {
    for (const ref of config.targets || []) {
      const target = readReply(replyDir, ref.jsonFile);
      if (target.type !== 'EXECUTABLE') continue;
      for (const artifact of target.artifacts || []) {
        if (typeof artifact.path !== 'string' || !artifact.path.endsWith('.elf')) continue;
        const elf = path.resolve(model.paths.build, artifact.path);
        const map = mapFromLink(target, model.paths.build) || elf.slice(0, -4) + '.map';
        // The original ELF reader finds same-name maps only. Explicitly named maps
        // can instead be opened directly with the original analyzer's map parser.
        const file = samePath(map, elf.slice(0, -4) + '.map') ? elf : map;
        if (seen.has(canonical(file))) continue;
        seen.add(canonical(file));
        artifacts.push({ file, elf, map, target: target.name, configuration: config.name });
      }
    }
  }
  return artifacts; // [] is authoritative; never fall back to obsolete ELF files.
}
async function discoverFromBuildApi(api) {
  const active = await api.getActiveBuildProject();
  if (!active) return null;
  const buildDir = await active.getBuildDirectory();
  if (!buildDir) return null;
  const configuration = typeof active.getActiveBuildType === 'function' ? await active.getActiveBuildType() : undefined;
  // Workspace folder can differ from cmake.sourceDirectory (for example firmware/).
  const sourceDir = cachedValue(buildDir, 'CMAKE_HOME_DIRECTORY');
  const dirs = [{ buildDir, sourceDir }];
  // Only inspect ExternalProject directories identified by the active project API.
  if (typeof api.getActiveCubeProject === 'function' && typeof api.getChildren === 'function') {
    try {
      const cube = await api.getActiveCubeProject();
      if (cube) for (const child of await api.getChildren(cube)) {
        if (child.isExternalProjectModule && child.buildDir) dirs.push({ buildDir: child.buildDir, sourceDir: child.sourceDir });
      }
    } catch (err) { console.info('[artifact-discovery] Optional child projects unavailable: ' + err.message); }
  }
  const files = [], seen = new Set();
  let supported = false;
  for (const item of dirs) {
    try {
      const artifacts = discoverBuildDirectory(item.buildDir, { sourceDir: item.sourceDir, configuration });
      if (artifacts === null) {
        if (fs.existsSync(path.join(item.buildDir, 'CMakeCache.txt'))) {
          supported = true;
          console.info('[artifact-discovery] CMake File API missing: run CMake: Configure in the active workspace.');
        }
        continue;
      }
      supported = true;
      for (const a of artifacts) {
        const key = canonical(a.file);
        if (!seen.has(key)) { seen.add(key); files.push(a.file.replace(/\\/g, '/')); }
      }
    } catch (err) {
      // A reply may be stale or being rewritten; do not guess a different artifact.
      supported = true;
      console.warn('[artifact-discovery] ' + err.message);
    }
  }
  if (!supported) return null;
  const signature = files.join('|');
  if (signature !== discoverFromBuildApi.lastSignature) {
    console.info('[artifact-discovery] Active artifacts: ' + (signature || '(none; configure/build current preset)'));
    discoverFromBuildApi.lastSignature = signature;
  }
  // Return configured paths before first link too, so original file watchers work.
  return files;
}
module.exports = { discoverBuildDirectory, discoverFromBuildApi };
