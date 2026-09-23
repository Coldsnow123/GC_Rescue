'use strict';
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const assert=require('node:assert/strict');
const {createRequire}=require('node:module');
const root=path.resolve('.');
const extension=path.join(process.env.USERPROFILE,'.vscode/extensions/stmicroelectronics.stm32cube-ide-build-analyzer-1.4.0/lib/extension.js');
const backup=path.join(process.env.LOCALAPPDATA,'C30DTools/BuildAnalyzer/stmicroelectronics.stm32cube-ide-build-analyzer-1.4.0/extension.original.js');
let preset='Debug';
const api={
 getActiveBuildProject:async()=>({getBuildDirectory:async()=>path.join(root,'build',preset),getActiveBuildType:async()=>preset}),
 getActiveFolderPath:async()=>root,
 getActiveCubeProject:async()=>({getName:()=>path.basename(root),getDirectory:()=>root}),
 getChildren:async()=>[],
 getBuildDir:async()=>path.join(root,'build',preset),
 getTargetNames:async()=>['STM32_Drivers','c03d-rescue-demo'],
 getConfiguration:async()=>({configurations:[{projects:[{project:{name:path.basename(root),buildDir:path.join(root,'build',preset)}}]}]})
};
function selector(file){
 const source=fs.readFileSync(file,'utf8');
 const match=/45454\(e,t,A\)\{([\s\S]*?)\},98712\(e,t,A\)\{/.exec(source);assert.ok(match,'Known extension module must exist');
 const deps={
  14942:{convertPathToPattern:p=>p.replace(/\\/g,'/')},
  91398:{Uri:{file:p=>({fsPath:p})},workspace:{workspaceFolders:[{uri:{fsPath:root}}]}},
  3859:{isNotConfiguredBuildProjectError:()=>false},
  3744:{sortFilePathArrayByTimeStamp:files=>files,getFilePathsFromDirArrayWithRegExp:()=>{throw Error('Unexpected recursive glob fallback');}},
  78980:{ACTIVE_CUBE_PRJ_BUILD_FILE:true},2466:{BUILD_ANALYZER_LOG_MODULE_TAG:'analyzer'},8690:{cubeBuildApi:api},2010:{cubePath:path},81092:{formatPathForVSCode:p=>p}
 };
 const out={};
 const run=vm.runInThisContext('(function(e,t,A,require){'+match[1]+'})',{filename:file+'#artifact-selector'});
 run({},out,id=>{assert.ok(id in deps,'Unknown dependency '+id);return deps[id];},createRequire(extension));
 return out.getAllBuildFilePathsFound;
}
(async()=>{
 const before=await selector(backup)();
 assert.equal(path.basename(before[0]),'demo.elf');console.log('Original selector:',before);
 const select=selector(extension);
 for(const value of ['Debug','Release','Debug']){
  preset=value;const result=await select();
  assert.equal(result.length,1);assert.equal(path.basename(result[0]),'c03d-rescue-demo.elf');
  assert.ok(fs.existsSync(result[0]));assert.ok(fs.existsSync(result[0].replace(/\.elf$/,'.map')));
  assert.ok(result[0].includes('/'+value+'/'));
  console.log('Patched selector:',value,result[0]);
 }
 console.log('PASS actual installed analyzer selector: original wrong guess, new actual artifact, Debug/Release/Debug switching');
})().catch(e=>{console.error(e);process.exit(1)});
