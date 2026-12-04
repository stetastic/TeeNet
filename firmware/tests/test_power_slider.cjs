const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const source=fs.readFileSync('main/dashboard.js','utf8');
const start=source.indexOf('function powerFactor('),end=source.indexOf('async function action(',start);
assert.ok(start>=0&&end>start);
const slider={value:'0'};
const state={single_power_per_amp_kw:.23,min_charge_a:7.8,max_charge_a:16,
 phase_switch_enabled:false,charge_phases:3,manual_phases:3};
const context=vm.createContext({state,$:id=>id==='current'?slider:null,format:n=>String(n)});
vm.runInContext(source.slice(start,end)+';globalThis.api={powerSteps,phaseForPower,selectedCurrent};',context);
const read=()=>Array.from(context.api.powerSteps());
assert.deepEqual(read(),[0,6,6.5,7,7.5,8,8.5,9,9.5,10,10.5,11]);
state.phase_switch_enabled=true;
assert.deepEqual(read(),[0,2,2.5,3,3.5,6,6.5,7,7.5,8,8.5,9,9.5,10,10.5,11]);
slider.value='1';assert.equal(context.api.phaseForPower(2),1);
assert.ok(context.api.selectedCurrent()>=7.8&&context.api.selectedCurrent()<9);
slider.value='5';assert.equal(context.api.phaseForPower(6),3);
assert.ok(context.api.selectedCurrent()>=7.8&&Math.abs(context.api.selectedCurrent()-6/.69)<.001);
slider.value='0';assert.equal(context.api.selectedCurrent(),0);
console.log('PASS: 3-phase slider unchanged, 1-phase steps added, 0.5 kW commands map to phases');

state.phase_switch_enabled=false;state.fixed_charge_phases=1;state.charge_phases=state.manual_phases=1;
assert.deepEqual(read(),[0,2,2.5,3,3.5]);
slider.value='1';assert.equal(context.api.phaseForPower(2),1);assert.ok(Math.abs(context.api.selectedCurrent()-2/.23)<.001);
state.fixed_charge_phases=3;state.charge_phases=state.manual_phases=3;
assert.deepEqual(read(),[0,6,6.5,7,7.5,8,8.5,9,9.5,10,10.5,11]);
console.log('PASS: fixed single-phase slider excludes 3-phase powers and preserves normal defaults');
state.min_charge_a=7.5;state.single_power_per_amp_kw=.2366;state.three_power_per_amp_kw=.7069;
assert(read().includes(5.5));slider.value=String(read().indexOf(5.5));assert(Math.abs(context.api.selectedCurrent()-5.5/.7069)<1e-7,'three-phase conversion must use the sum, not three times L1');
slider.value=String(read().indexOf(11));assert(Math.abs(context.api.selectedCurrent()-11/.7069)<1e-7);
console.log('PASS: configured 5.5/11-kW steps use measured unequal phase voltages');

state.min_charge_a=8.7;state.three_power_per_amp_kw=.708;
assert(read().includes(6.2));assert(!read().includes(6));assert(!read().includes(5.5));slider.value=String(read().indexOf(6.2));
assert(context.api.selectedCurrent()>=8.7,'displayed step must respect the configured current floor');
console.log('PASS: nominal 6-kW step with measured voltages retains safe current floor');

const target=context.activeTargetPower;
const live={target_current_a:10,power_per_amp_kw:.707,current_a:16,estimate_w:8500};
assert.equal(target(live,true),10*.707);
assert.equal(target({target_current_a:10,charge_phases:1,single_power_per_amp_kw:.238},true),10*.238);
assert.equal(target({...live,target_current_a:0},true),0);
assert.equal(target({...live,target_current_a:null},true),null);
assert.equal(target({target_current_a:10},true),null);
assert.equal(target(live,false),null);

const controls=new Map();
function control(id){
  if(!controls.has(id))controls.set(id,{id,classList:{toggle(){}},setAttribute(){}});
  return controls.get(id);
}
context.$=control;
context.online=true;
control('mode').value='pv';
const stopped={enabled:false,charge_phases:3,phase_switch_enabled:true,max_charge_a:16,pv_preview_kw:3.1,pv_preview_phases:1};
context.renderPowerControl(stopped,0);
assert.equal(control('power-control-label').textContent,'Automatischer Sollwert');
assert.equal(control('pv-current').value,'3.1');
assert(!controls.has('phase-choice'));
assert.equal(control('power-max').textContent,'11 kW');
context.renderPowerControl({...stopped,enabled:true,power_per_amp_kw:.70},11.2);
assert.equal(control('power-control-label').textContent,'Automatischer Sollwert');
assert.equal(control('pv-current').max,'11');
assert.equal(control('pv-current').value,'11');
assert.equal(control('desired-power').textContent,'11.2 kW');
context.renderPowerControl({...stopped,pv_preview_kw:null},0);
assert.equal(control('desired-power').textContent,'—');
context.online=false;
context.renderPowerControl(stopped,0);
assert.equal(control('desired-power').textContent,'—');
