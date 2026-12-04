const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const preview=process.argv[2]||'preview';
const schema=JSON.parse(fs.readFileSync(preview+'/expert-schema.json','utf8'));
const storage='teenet-demo-expert-v1';
function demo(store,clock=Date,heatpump){
 const location={origin:'http://demo.local',search:''};
 const window={location,TeeNetHeatpumpDemo:heatpump,fetch:async path=>{
  assert.equal(path,'/expert-schema.json','Unexpected real network');
  return new Response(JSON.stringify(schema));
 }};
 const context={window,location,URL,URLSearchParams,Response,Date:clock,Math,Number,String,Map,JSON,
  document:{addEventListener(){}},localStorage:{getItem:key=>store.get(key)||null,setItem:(key,value)=>store.set(key,value)}};
 for(const name of ['demo-api.js','evcc-demo-api.js','expert-demo-api.js'])vm.runInNewContext(fs.readFileSync(preview+'/'+name,'utf8'),context);
 return {read:async path=>(await window.fetch(path)).json(),post:async(path,data)=>{
  const response=await window.fetch(path,{method:'POST',body:JSON.stringify(data)});
  assert.equal(response.status,200,await response.clone().text());return response.json();
 }};
}
async function testPvPreview(){
 let now=Date.now();
 const clock=class extends Date {static now(){return now;}};
 const store=new Map([['teenet-demo-terms','2026-10-09.2']]);
 const d=demo(store,clock,{physicalWatts:()=>4650}); // 8200 W PV - 1450 W household - 4650 W heat pump.
 await d.post('/api/control',{enabled:false});
 await d.post('/api/config',{fixed_charge_phases:1,phase_switch_enabled:false,battery_protect:false,zero_feed_enabled:true,basic_mode:false,charge_plan_enabled:true});
 await d.post('/api/reboot',{});
 let s=await d.read('/api/status');
 assert.equal(s.pv_start_threshold_a,8.8);assert.equal(s.pv_preview_kw,2.1);assert.equal(s.pv_preview_phases,1);
 await d.post('/api/expert',{pin:'4040',action:'save',values:{MIN_CURRENT:8,PV_START_MARGIN:2}});
 assert.equal((await d.read('/api/status')).pv_start_threshold_a,8.8,'pending values are not active');
 await d.post('/api/reboot',{});
 s=await d.read('/api/status');
 assert.equal(s.min_charge_a,8);assert.equal(s.pv_start_threshold_a,10);
 assert.equal(s.pv_preview_kw,0);assert.equal(s.pv_preview_phases,null);
 await d.post('/api/plan',{active:true,mode:'manual',kwh:10,deadline_epoch:now/1000+60});
 now+=61000;
 s=await d.read('/api/status');
 assert.equal(s.enabled,false);assert(s.wallbox_w>0);
 assert.equal(s.pv_preview_kw,null,'old plan-end meter sample must not produce an idle preview');
 assert.equal((await d.read('/api/status')).wallbox_w,0);
 console.log('PASS: idle PV preview uses active expert thresholds and waits for plan-end rundown');
}
(async()=>{
 const store=new Map([['teenet-demo-terms','2026-10-09.2'],[storage,JSON.stringify({PV_START:20})]]);
 let d=demo(store);
 assert.deepEqual(await d.read('/api/theme'),{theme:'unset',view:'graphic',density:'standard',graphic_notice_pending:false});
 await d.post('/api/theme',{view:'standard'});await d.post('/api/theme',{density:'compact'});
 assert.equal((await demo(store).read('/api/theme')).view,'standard');assert.equal((await demo(store).read('/api/theme')).density,'compact');
 store.set('teennet-view','invalid');store.set('teennet-density','invalid');
 const fallback=await demo(store).read('/api/theme');assert.equal(fallback.view,'graphic');assert.equal(fallback.density,'standard');
 assert.equal((await d.read('/api/status')).reboot_required,true,'saved expert change is pending');
 await d.post('/api/reboot',{});
 assert.equal((await d.read('/api/status')).reboot_required,false,'real UI reboot clears expert restart');
 d=demo(store);
 assert.equal((await d.read('/api/status')).reboot_required,false,'active expert values survive page reload');
 const info=await d.post('/api/expert',{pin:'4040',action:'read'});
 assert.equal(info.active[schema.parameters.findIndex(p=>p.id==='PV_START')],20);
 await d.post('/api/control',{enabled:false});
 assert.equal((await d.post('/api/expert',{pin:'4040',action:'save',values:{PV_START:25}})).reboot_required,true);
 assert.equal((await d.post('/api/expert',{pin:'4040',action:'save',values:{PV_START:20}})).reboot_required,false,'reverting to active removes pending restart');
 assert.equal((await d.read('/api/status')).reboot_required,false);
 await d.post('/api/config',{wifi_ssid:'Changed local demo network'});
 const result=await d.post('/api/expert',{pin:'4040',action:'save',values:{PV_START:20}});
 assert.equal(result.restart_needed,false);
 assert.equal(result.reboot_required,true,'expert save preserves pending network restart');
 await d.post('/api/reboot',{});
 assert.equal((await d.read('/api/status')).reboot_required,false);
 console.log('PASS: expert restart, reload, reverting changes and independent network restart');
 await testPvPreview();
})().catch(error=>{console.error(error);process.exit(1);});
