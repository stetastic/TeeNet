const {test}=require('node:test');
const assert=require('node:assert/strict');
const {model}=require('../main/energy.js');
test('both dashboard views distinguish unknown setpoints and readings from a real stop',()=>{
 const fs=require('node:fs'),vm=require('node:vm');
 const dashboard=fs.readFileSync('main/dashboard.js','utf8');
 const targetCalculation=dashboard.slice(dashboard.indexOf('function activeTargetPower('),dashboard.indexOf('function renderPowerControl('));
 const renderTarget=dashboard.split('\n').filter(line=>line.includes('const targetKw=activeTargetPower(')||line.includes("$('charge-target').textContent=")).join('\n');
 const energy=fs.readFileSync('main/energy.js','utf8');
 const start=energy.indexOf(' function render(){',energy.indexOf(' function renderVehicle(){'));
 const end=energy.indexOf(' function setExpanded(',start);
 assert.ok(targetCalculation&&renderTarget&&start>=0&&end>start);
 const {wallboxDisplayReading}=require('../main/energy.js');
 const target={},readings={};
 const ctx=vm.createContext({expanded:true,connected:true,valid:true,$:()=>target,
  powerFactor:()=>.69,wallboxDisplayReading,format:n=>Number.isFinite(n)?n:'—',
  TeeNetChargeCurve:{show(){}},chart:{},renderVehicle(){},
  panel:{querySelector(){return {};}},document:{getElementById(){return {};}},
  put:(key,val)=>{readings[key]=val;}});
 vm.runInContext(targetCalculation+energy.slice(start,end),ctx);
 for(const [current,watts,phaseFields,online,expectedTarget,expectedPower] of [
  [null,null,{},true,'—','—'],[0,0,{},true,0,0],[10,6900,{power_per_amp_kw:.69},true,10*.69,6.9],
  [10,6900,{charge_phases:3,three_power_per_amp_kw:.69},true,10*.69,6.9],
  [10,6900,{three_power_per_amp_kw:.69},true,'—',6.9],[10,6900,{power_per_amp_kw:.69},false,'—','—']
 ]){
  ctx.valid=ctx.connected=online;
  ctx.s=ctx.state={target_current_a:current,...phaseFields,wallbox_w:watts,estimate_w:null,feedback_ok:true,actual_a:[10,10,10]};
  vm.runInContext('{'+renderTarget+'}\nrender();',ctx);
  assert.equal(target.textContent,expectedTarget);
  assert.equal(readings['[data-expanded-target]'],target.textContent);
  assert.equal(readings['[data-expanded-power]'],expectedPower);
 }
});
test('the small wallbox stays visible beside a selected profile and without one',()=>{
 const fs=require('node:fs'),vm=require('node:vm'),code=fs.readFileSync('main/energy.js','utf8');
 const block=code.slice(code.indexOf(" const art=find('.en-car-art')"),code.indexOf(" const sources=[["));
 assert(block.length>0);
 const children=[],classes=new Set();
 const node=()=>({attrs:{},setAttribute(k,v){this.attrs[k]=v;},getAttribute(k){return this.attrs[k];},toggleAttribute(k,v){if(v)this.attrs[k]='';else delete this.attrs[k];}});
 const button={append(n){children.push(n);},querySelector(q){return children.find(n=>(n.className||n.attrs.class||'').split(' ').includes(q.slice(1)));},classList:{toggle(k,v){if(v)classes.add(k);else classes.delete(k);}}};
 const art={...node(),closest(){return button;}};
 const ctx={online:true,m:{carVisible:true},profile:{active:true,image:'local-car.webp',name:'Car'},find(){return art;},document:{createElement:node,createElementNS:node}};
 vm.createContext(ctx);const render=()=>vm.runInContext('(()=>{'+block+'})()',ctx);
 render();const charger=button.querySelector('.en-profile-charger');assert(charger);assert(!('hidden' in charger.attrs));assert(classes.has('en-with-profile'));
 ctx.profile.active=false;render();assert(!('hidden' in charger.attrs));assert(!classes.has('en-with-profile'));
 ctx.profile.active=true;ctx.online=false;render();assert(!('hidden' in charger.attrs));
 ctx.online=true;render();assert(!('hidden' in charger.attrs));assert.equal(children.length,2,'polling reuses the image and wallbox');
});
const live={basic_mode:false,zero_feed_enabled:true,feedback_ok:true,actual_a:[9,0,0],wallbox_w:2070,house_meter_ok:true,house_power_w:2000,pv_display_enabled:true,pv_generation_w:1500,battery_protect:true,battery_power_ok:true,battery_soc_ok:true,battery_soc_pct:60,battery_charge_w:0,battery_discharge_w:1200,mode:'pv'};
test('mixed PV, battery and grid retain independent flow directions',()=>{
 const m=model(live,true);assert.equal(m.scene,'grid');assert.equal(m.pvFlow,true);assert.equal(m.batteryFlow,'discharge');assert.equal(m.gridFlow,'import');assert.equal(m.carHappy,false);assert.equal(m.houseLoad,2630);
 assert.equal(m.houseMood,'sad');
});

test('3 kW net import makes the house frown even when PV mainly supplies the car',()=>{
 const solar={...live,pv_generation_w:6350,house_power_w:3000,battery_discharge_w:0,wallbox_w:8000,actual_a:[11.6,11.6,11.6]};
 for(const mode of ['pv','manual']){
  const m=model({...solar,mode},true);
  assert.equal(m.houseMood,'sad');assert.equal(m.carHappy,true);
  assert.equal(m.gridFlow,'import');assert.equal(m.houseLoad,1350);
 }
 const surplus=model({...solar,house_power_w:-1500,wallbox_w:0,actual_a:[0,0,0]},true);
 assert.equal(surplus.gridFlow,'export');assert.equal(surplus.houseMood,'happy');assert.equal(surplus.carHappy,false);
 const balanced=model({...solar,house_power_w:45,wallbox_w:0,actual_a:[0,0,0]},true);
 assert.equal(balanced.gridFlow,'idle');assert.equal(balanced.houseMood,'happy');
});

test('house reacts to fresh net import even if PV or battery values are missing',()=>{
 const known={...live,battery_discharge_w:0};
 for(const extra of [{},{pv_display_enabled:false},{battery_power_ok:false}]){
  assert.equal(model({...known,...extra},true).houseMood,'sad');
 }
 assert.equal(model({...known,pv_generation_w:0,house_power_w:0,battery_discharge_w:4000},true).houseMood,'neutral');
 const unavailable=model({...known,house_meter_ok:false},true);
 assert.equal(unavailable.houseMood,'neutral');assert.equal(unavailable.carHappy,false);
 assert.equal(model(known,false).houseMood,'neutral');
});

test('HTTP estimate animates the wallbox only with confirmed charging and stops immediately',()=>{
 const http={...live,feedback_ok:false,shell_http_control_enabled:true,enabled:true,wallbox_estimate_valid:true,
  wallbox_estimate_source:'http_pilot',wallbox_estimate_age_ms:100,wallbox_estimated_a:[10,10,10],wallbox_estimated_w:6900};
 const waiting=model({...http,vehicle_status_known:true,vehicle_connection_state:'connected'},true);
 assert.equal(waiting.carPower,6900);assert.equal(waiting.carFlow,'unknown');
 const charging={...http,vehicle_status_known:true,vehicle_connection_state:'charging'};
 const active=model(charging,true);
 assert.equal(active.carFlow,'forward');assert.equal(active.phaseCurrents,null);
 assert.equal(model({...charging,wallbox_estimate_age_ms:5000},true).carFlow,'unknown');
 const stopped=model({...charging,enabled:false},true);
 assert.equal(stopped.carFlow,'idle');assert.equal(stopped.carPower,0);
});

test('zero, missing and offline values are distinct and never animate stale data',()=>{
 assert.equal(model({...live,house_power_w:0,pv_generation_w:0},true).gridFlow,'idle');
 const missing=model({...live,house_meter_ok:false,pv_generation_w:null,battery_power_ok:false},true);assert.equal(missing.grid,null);assert.equal(missing.pvFlow,false);assert.equal(missing.batteryFlow,'unknown');
 assert.equal(missing.houseLoad,null);
 const offline=model(live,false);assert.equal(offline.charging,false);assert.equal(offline.grid,null);assert.equal(offline.solarVisible,false);assert.equal(offline.batteryVisible,false);
});
test('optional equipment stays hidden; vehicle presence is independent of SOC',()=>{
 const m=model({...live,battery_protect:false,pv_display_enabled:false,vehicle_soc_enabled:false},true);assert.equal(m.solarVisible,false);assert.equal(m.batteryVisible,false);assert.equal(m.carSoc,null);assert.equal(m.carVisible,true);
 assert.equal(model({...live,actual_a:[0,0,0],vehicle_status_known:true,vehicle_connection_state:'disconnected'},true).carVisible,false);
 assert.equal(model({...live,vehicle_status_known:true,vehicle_connection_state:'disconnected'},true).carVisible,true);
});

test('basic mode and disabled house-meter functions never retain old flow values',()=>{
 const stale={...live,vehicle_soc_enabled:true,car_soc_pct:64};
 const basic=model({...stale,basic_mode:true},true);
 assert.equal(basic.gridVisible,false);assert.equal(basic.grid,null);
 assert.equal(basic.solarVisible,false);assert.equal(basic.batteryVisible,false);assert.equal(basic.carSoc,null);
 const noGrid=model({...stale,zero_feed_enabled:false,grid_guard_enabled:false},true);
 assert.equal(noGrid.gridVisible,false);assert.equal(noGrid.gridFlow,'unknown');assert.equal(noGrid.grid,null);
 assert.equal(noGrid.solarVisible,true);assert.equal(noGrid.batteryVisible,true);
 const restored=model({...stale,zero_feed_enabled:false,grid_guard_enabled:true},true);
 assert.equal(restored.gridVisible,true);assert.equal(restored.grid,2000);
});

test('house demand balances generation, storage and the separate wallbox branch',()=>{
 for(const values of [
  {pv_generation_w:9000,house_power_w:-2500,battery_charge_w:5000,battery_discharge_w:0,wallbox_w:0},
  {pv_generation_w:4500,house_power_w:2000,battery_charge_w:0,battery_discharge_w:3000,wallbox_w:7000},
  {pv_generation_w:0,house_power_w:4500,battery_charge_w:0,battery_discharge_w:2500,wallbox_w:6000}
 ]){
  const m=model({...live,...values},true);
  assert.ok(m.houseLoad>=0);
  assert.equal(m.pv+m.grid-m.battery-m.carPower-m.houseLoad,0);
 }
});

test('inconsistent readings do not invent zero house consumption',()=>{
 const m=model({...live,pv_generation_w:1000,house_power_w:0,battery_charge_w:0,battery_discharge_w:0,wallbox_w:7000},true);
 assert.equal(m.houseLoad,null);
 assert.equal(m.houseVisible,true);
 assert.equal(m.houseNote,'Messwerte werden abgeglichen');
});

test('house position survives charging transients and missing samples',()=>{
 for(const values of [{wallbox_w:12000},{feedback_ok:false},{house_meter_ok:false}]){
  const m=model({...live,...values},true);
  assert.equal(m.houseLoad,null);assert.equal(m.houseVisible,true);
 }
 assert.equal(model(live,false).houseVisible,true);
 assert.equal(model({...live,basic_mode:true},true).houseVisible,false);
 assert.equal(model({...live,zero_feed_enabled:false,grid_guard_enabled:false},true).houseVisible,false);
});

test('moon replaces the sun only below a known 0.1 kW PV reading',()=>{
 for(const pv of [0,6.6,99.9]){
  const m=model({...live,pv_generation_w:pv},true);
  assert.equal(m.pvNight,true);assert.equal(m.solarVisible,true);
 }
 for(const pv of [100,100.1,1000])assert.equal(model({...live,pv_generation_w:pv},true).pvNight,false);
 for(const extra of [{pv_generation_w:null},{pv_display_enabled:false},{basic_mode:true}]){
  const m=model({...live,...extra},true);assert.equal(m.pvNight,false);assert.equal(m.solarVisible,false);
 }
 assert.equal(model(live,false).pvNight,false);
});

test('phase detail preserves zero readings and marks estimates, never stale currents',()=>{
 const measured=model({...live,actual_a:[10.2,0,0],power_is_extrapolated:true},true);
 assert.deepEqual(measured.phaseCurrents,[10.2,0,0]);assert(measured.currentsEstimated);
 assert.equal(model(live,true).currentsEstimated,false);
 for(const s of [{...live,feedback_ok:false},{...live,actual_a:[9,null,0]},{...live,actual_a:[9,-1,0]}]){
  assert.equal(model(s,true).phaseCurrents,null);assert.equal(model(s,true).currentsEstimated,false);
 }
 assert.equal(model(live,false).phaseCurrents,null);
});
