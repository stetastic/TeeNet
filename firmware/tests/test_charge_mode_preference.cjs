const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const source = fs.readFileSync('main/dashboard.js', 'utf8');
const helpers = source.slice(source.indexOf('function displayedChargeMode('), source.indexOf('reasons.charge_ended='));
const handlers = source.slice(source.indexOf("document.querySelectorAll('[data-mode]').forEach(el=>el.addEventListener('click'"), source.indexOf("$('control-form').addEventListener('submit'"));
const requests = source.slice(source.indexOf('async function refreshDashboardStatus('),source.indexOf('function applyPowerOnRelease('));
assert(!source.includes('teennet-charge-mode'));

function dashboard(device) {
  const field = {value: 'manual'}, buttons = {}, calls = [];
  let task;
  const ctx = vm.createContext({
    state:null, online:true, busy:false, dirty:false, powerQueued:false, statusPromise:null,
    document:{querySelectorAll:()=>['manual','pv'].map(mode=>({
      dataset:{mode}, addEventListener:(event,fn)=>{buttons[mode]=fn;}
    }))},
    $:()=>field, action:fn=>{task=fn();}, toast:()=>{},
    pollStatus:async()=>{ctx.state={...device};field.value=ctx.displayedChargeMode(ctx.state);},
    api:async(path,body)=>{
      assert.equal(path,'/api/control');
      assert.deepEqual(Object.keys(body),['preferred_mode']);
      calls.push(body.preferred_mode);
      if(device.fail)throw new Error('Nicht gespeichert');
      device.preferred_mode=body.preferred_mode;
      if(device.enabled)device.mode=body.preferred_mode;
    }
  });
  vm.runInContext(helpers,ctx);
  vm.runInContext(requests,ctx);
  vm.runInContext(handlers,ctx);
  ctx.pollStatus();
  return {field,calls,poll:ctx.pollStatus, choose:async mode=>{task=null;buttons[mode]();await task;}};
}

function checkControlLocks(device) {
  const elements=new Map();
  function field(id){
    if(!elements.has(id))elements.set(id,{id,closest:()=>null,elements:{}});
    return elements.get(id);
  }
  field('mode').value='manual';
  const modes=['manual','pv'].map(mode=>({dataset:{mode}})), slider=field('current');
  const ctx=vm.createContext({$:field,state:device,online:true,busy:false,initialized:true,configSaving:false,
    meterScanning:false,previewRunning:false,window:{},document:{querySelectorAll:selector=>selector==='[data-mode]'?modes:[]},
    scanUi:role=>({button:field(role)}),updateTail485(){},updateHttpControlSetting(){}});
  const writes=source.slice(source.indexOf('function writes()'),source.indexOf('function showConnection('));
  vm.runInContext(helpers+writes,ctx);
  for(const [changes,modeLocked,powerLocked] of [
    [{},false,false],[{external_mode_input_enabled:true},true,false],[{charge_plan:{active:true}},true,true],
    [{evcc_test_enabled:true},true,true],[{phase_test_active:true},true,true],
    [{firmware_check_pending:true},true,true],[{reboot_required:true},true,true]
  ]){
    ctx.state={...device,...changes};
    ctx.writes();
    for(const button of modes)assert.equal(button.disabled,modeLocked,JSON.stringify(changes));
    assert.equal(slider.disabled,powerLocked,JSON.stringify(changes));
  }
  ctx.state={...device,zero_feed_enabled:false};ctx.writes();
  assert.deepEqual(modes.map(button=>button.disabled),[false,true]);
  ctx.state=device;
  for(const [connected,sending] of [[false,false],[true,true]]){
    ctx.online=connected;ctx.busy=sending;ctx.writes();assert(modes.every(button=>button.disabled)&&slider.disabled);
  }
}

async function checkCancelledStart(){
  let pending;
  const calls=[];
  const ctx=vm.createContext({state:{enabled:false,preferred_mode:'manual'},powerQueued:true,dirty:true,
    online:true,busy:false,statusPromise:null,$:()=>({value:'manual'}),selectedCurrent:()=>9,selectedPower:()=>6,
    window:{teenetVehicles:{beforeStart:async()=>false}},action:fn=>{pending=fn();},
    pollStatus:async()=>{calls.push('status');},api:()=>{calls.push('command');}});
  const slider=source.slice(source.indexOf('function applyPowerOnRelease('),source.indexOf("document.querySelectorAll('[data-mode]').forEach(el=>el.addEventListener('click'"));
  vm.runInContext(requests+slider,ctx);
  ctx.applyPowerOnRelease();await pending;
  assert.deepEqual(calls,['status'],'cancelling the start prompt restores the saved power without sending a command');
  assert.equal(ctx.dirty,false);
}

(async()=>{
  const device={enabled:false,mode:'off',zero_feed_enabled:true,preferred_mode:'manual'};
  const pc=dashboard(device), phone=dashboard(device);
  await pc.choose('pv');
  assert.equal(device.enabled,false);assert.equal(device.mode,'off');
  await phone.poll();assert.equal(phone.field.value,'pv');
  assert.equal(dashboard(device).field.value,'pv');
  device.enabled=true;device.mode='pv';
  await phone.poll();await phone.choose('manual');
  assert.equal(device.enabled,true);assert.equal(device.mode,'manual');
  await pc.poll();assert.equal(pc.field.value,'manual');
  device.enabled=false;device.mode='off';
  await phone.poll();device.fail=true;
  await assert.rejects(phone.choose('pv'),/Nicht gespeichert/);
  assert.equal(phone.field.value,'manual');assert.equal(device.preferred_mode,'manual');
  delete device.fail;
  for(const override of [{zero_feed_enabled:false},{basic_mode:true},{evcc_test_enabled:true},
    {charge_plan:{active:true}},{external_mode_input_enabled:true},{reboot_required:true}]){
    const limited=dashboard({...device,...override});
    await limited.choose('pv');assert.equal(limited.calls.length,0);
  }
  assert.equal(dashboard({...device,external_mode_input_enabled:true,external_mode_contact:true}).field.value,'pv');
  assert.equal(dashboard({...device,charge_plan_enabled:true,charge_plan:{active:true,mode:'pv'}}).field.value,'pv');
  const fields={mode:{value:'manual'},current:{value:'edited'}};
  const render=source.slice(source.indexOf("$('current').max=powerSteps()"),source.indexOf("document.querySelector('.mode-picker').hidden"));
  const rendering=vm.createContext({s:device,dirty:true,powerQueued:false,$:id=>fields[id],powerSteps:()=>[0,6],powerStepForCurrent:()=>1});
  vm.runInContext(helpers+render,rendering);
  assert.equal(fields.current.value,'edited','polling in manual mode preserves the in-progress edit');
  rendering.s={...device,preferred_mode:'pv'};
  vm.runInContext(helpers+render,rendering);
  assert.equal(fields.mode.value,'pv','other form edits must not freeze the device-wide mode');
  assert.equal(fields.current.value,1,'an edit interrupted by external mode selection must not outlive manual control');
  assert.equal(rendering.dirty,false);
  assert.equal(device.preferred_mode,'manual','displaying an external mode must not replace the chosen mode');
  checkControlLocks(device);
  await checkCancelledStart();
  console.log('PASS: dashboard selection is device-wide; choosing while stopped, live changes, rejected writes and external control');
})().catch(e=>{console.error(e);process.exitCode=1;});
