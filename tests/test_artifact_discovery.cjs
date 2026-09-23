'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { discoverBuildDirectory: discover, discoverFromBuildApi: fromApi } = require('../tools/build-analyzer/workspace-artifact-discovery.cjs');
const root = path.resolve('build/tests/artifact-discovery-' + Date.now());
fs.mkdirSync(root, {recursive:true});
function fixture(name, targets, configs=['Debug']) {
 const dir=path.join(root,name), src=path.join(dir,'source'), build=path.join(dir,'build'), reply=path.join(build,'.cmake/api/v1/reply');
 fs.mkdirSync(src,{recursive:true});fs.mkdirSync(reply,{recursive:true});
 const write=(file,data)=>fs.writeFileSync(path.join(reply,file),JSON.stringify(data));
 const configurations=configs.map((name,ci)=>({name,targets:targets.map((t,ti)=>{
  const jsonFile=`target-${ci}-${ti}.json`;let obj={name:'logical_'+ti,type:'EXECUTABLE',artifacts:[{path:typeof t==='string'?t:t.path}],...t};
  if(typeof t==='string')obj={name:'logical_'+ti,type:'EXECUTABLE',artifacts:[{path:t.replace('$config',name)}]};
  write(jsonFile,obj);return {name:obj.name,jsonFile};
 })}));
 write('codemodel.json',{paths:{source:src,build},configurations});
 write('index-2026-09-22T10-00-00.json',{objects:[{kind:'codemodel',version:{major:2},jsonFile:'codemodel.json'}]});
 return {dir,src,build,reply,write};
}
function api(f,config='Debug'){return {getActiveBuildProject:async()=>({getBuildDirectory:async()=>f.build,getActiveBuildType:async()=>config}),getActiveFolderPath:async()=>f.src};}
let passed=0;
async function test(name,fn){await fn();passed++;console.log('PASS '+name);}
(async()=>{
 await test('target name differs from artifact + object library ignored',()=>{
  const f=fixture('different names',['output/custom-fw.elf',{type:'OBJECT_LIBRARY',artifacts:[{path:'drivers.elf'}]}]);
  const r=discover(f.build);assert.equal(r.length,1);assert.equal(r[0].elf,path.join(f.build,'output/custom-fw.elf'));
  assert.equal(fs.existsSync(r[0].elf),false); // Preserve expected outputs before first build for watchers.
 });
 await test('latest index excludes stale target metadata and stray ELF',()=>{
  const f=fixture('stale',['current.elf']);f.write('target-old.json',{type:'EXECUTABLE',artifacts:[{path:'old.elf'}]});
  f.write('codemodel-old.json',{paths:{source:f.src,build:f.build},configurations:[{name:'Debug',targets:[{jsonFile:'target-old.json'}]}]});
  f.write('index-2020-01-01.json',{objects:[{kind:'codemodel',version:{major:2},jsonFile:'codemodel-old.json'}]});
  fs.writeFileSync(path.join(f.build,'old.elf'),'stale');assert.equal(discover(f.build)[0].elf,path.join(f.build,'current.elf'));
 });
 await test('absolute artifacts and multiple executable targets',()=>{
  const output=path.join(root,'separate-output','absolute.elf'),f=fixture('multiple',['a.elf',output]);
  const r=discover(f.build);assert.equal(r.length,2);assert.equal(r[1].elf,output);
 });
 await test('active multi-config + missing selection rejected',()=>{
  const f=fixture('multi-config',['$config/fw.elf'],['Debug','Release']);
  assert.equal(discover(f.build,{configuration:'Release'})[0].elf,path.join(f.build,'Release/fw.elf'));
  assert.throws(()=>discover(f.build),/Select an active/);
 });
 await test('explicit differently named map including spaces',()=>{
  for (const fragment of ['-Wl,-Map="maps/custom firmware.map"','"-Wl,-Map=maps/custom firmware.map"','-Map "maps/custom firmware.map"','"-Wl,-Map=maps/custom firmware.map,--cref"','"-Wl,--gc-sections,-Map=maps/custom firmware.map"','-Xlinker -Map -Xlinker "maps/custom firmware.map"','"-Wl,-Map,maps/custom firmware.map"']) {
   const f=fixture('quoted-'+passed+'-'+Math.random(),[{path:'fw.elf',link:{commandFragments:[{fragment}]}}]);
   assert.equal(discover(f.build)[0].file,path.join(f.build,'maps/custom firmware.map'));
  }
 });
 await test('valid empty executable set does not scan stale outputs',()=>{
  const f=fixture('empty',[{type:'OBJECT_LIBRARY',artifacts:[]}]);fs.writeFileSync(path.join(f.build,'old.elf'),'stale');
  assert.deepEqual(discover(f.build),[]);
 });
 await test('switch workspaces/presets uses current API every time',async()=>{
  const a=fixture('board-a',['a.elf']),b=fixture('board-b',['b.elf']);
  let active=a;const state={getActiveBuildProject:async()=>({getBuildDirectory:async()=>active.build,getActiveBuildType:async()=>'Debug'}),getActiveFolderPath:async()=>active.src};
  assert.deepEqual(await fromApi(state),[path.join(a.build,'a.elf').replace(/\\/g,'/')]);
  active=b;assert.deepEqual(await fromApi(state),[path.join(b.build,'b.elf').replace(/\\/g,'/')]);
 });
 await test('malformed latest reply never selects older valid data',async()=>{
  const f=fixture('incomplete',['fw.elf']);fs.writeFileSync(path.join(f.reply,'index-2099-01-01.json'),'{');
  assert.deepEqual(await fromApi(api(f)),[]);
 });
 await test('moved source and build cache rejected',()=>{
  const f=fixture('moved',['fw.elf']);assert.throws(()=>discover(f.build,{sourceDir:root}),/different source/);
  const m=JSON.parse(fs.readFileSync(path.join(f.reply,'codemodel.json')));m.paths.build=root;f.write('codemodel.json',m);
  assert.throws(()=>discover(f.build),/directory moved/);
 });
 await test('external project restricted to API-reported child',async()=>{
  const a=fixture('parent',[{type:'UTILITY',artifacts:[]}]),b=fixture('external',['child.elf']);const q=api(a);
  q.getActiveCubeProject=async()=>({});q.getChildren=async()=>[{isExternalProjectModule:true,buildDir:b.build,sourceDir:b.src}];
  assert.deepEqual(await fromApi(q),[path.join(b.build,'child.elf').replace(/\\/g,'/')]);
 });
 await test('unconfigured build retains original fallback',()=>assert.equal(discover(path.join(root,'missing')),null));
 await test('CMake cache without File API never falls back to guessed filename',async()=>{
  const f=fixture('no-model',['fw.elf']);
  fs.writeFileSync(path.join(f.build,'CMakeCache.txt'),'CMAKE_HOME_DIRECTORY:INTERNAL='+f.src);
  fs.renameSync(f.reply,f.reply+'-archived');
  assert.deepEqual(await fromApi(api(f)),[]);
 });
 await test('source subdirectory is distinct from workspace root',async()=>{
  const f=fixture('source-subdirectory',['fw.elf']);
  fs.writeFileSync(path.join(f.build,'CMakeCache.txt'),'CMAKE_HOME_DIRECTORY:INTERNAL='+f.src);
  const q=api(f);q.getActiveFolderPath=async()=>f.dir;
  assert.deepEqual(await fromApi(q),[path.join(f.build,'fw.elf').replace(/\\/g,'/')]);
 });
 console.log(`RESULT ${passed} discovery tests passed`);
})().catch(e=>{console.error(e);process.exit(1)});
