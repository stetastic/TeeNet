#include "charge_counter.h"
#include "ems_core.h"
#include "charge_sessions.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static const int64_t epoch=1793260800000LL;
static charge_counter_input_t input(int64_t ms,double wh){return (charge_counter_input_t){.fresh=true,.present=true,.host="wallbox",.identity="T1",.card="A",.energy_valid=true,.raw_wh=wh,.sample_ms=ms,.now_ms=ms,.epoch_ms=epoch+ms};}
static charge_counter_delta_t step(charge_counter_t *c,int64_t ms,double wh){charge_counter_input_t i=input(ms,wh);return charge_counter_step(c,true,&i);}
static double day(const energy_t *e,unsigned date){for(unsigned j=0;j<EMS_DAYS;j++)if(e->store.days[j].date==date)return e->store.days[j].wh[0];return 0;}
static void batched_readings(void){
    charge_counter_t counter={0};
    sessions_t session;
    sessions_init(&session);
    sessions_meter_mode(&session,true,false);
    for(int64_t ms=1000;ms<=11000;ms+=1000){
        charge_counter_delta_t delta=step(&counter,ms,ms<11000?0:30);
        sessions_step(&session,ms,epoch+ms,20261029,10800,ms+2000,
                      ms<6000?10800:0,ms+2000,.25f,.08f);
        if(delta.to_ms)sessions_add_metered(&session,ms,epoch+ms,20261029,delta.wh,delta.gap);
        if(ms==11000){
            assert(delta.wh==30&&!delta.gap&&delta.from_ms==1000&&delta.to_ms==11000);
            assert(fabs(session.pending_session.grid_wh-15)<.001);
            assert(fabs(session.pending_session.solar_wh-15)<.001);
            assert(fabs(session.pending_session.cost_eur-.00495)<.00001);
        }
    }
    assert(!counter.rejected);
    /* More than 15 s between increments is not a data gap if fresh polls arrive. */
    for(int64_t ms=12000;ms<=31000;ms+=1000){
        charge_counter_delta_t delta=step(&counter,ms,ms<31000?30:90);
        if(ms<31000)assert(!delta.to_ms);
        else assert(delta.wh==60&&!delta.gap&&delta.from_ms==11000);
    }
    /* Restore exactly the last *value* anchor even if the ESP rebooted after
       receiving later polls with the same value. Count the backfill once. */
    assert(!step(&counter,32000,90).to_ms);
    charge_counter_t restored={.saved=counter.saved,.restored=true};
    charge_counter_input_t i=input(1000,90);i.epoch_ms=epoch+35000;
    assert(!charge_counter_step(&restored,true,&i).to_ms);
    i=input(7000,120);i.epoch_ms=epoch+41000;
    charge_counter_delta_t delta=charge_counter_step(&restored,true,&i);
    assert(delta.wh==30&&delta.gap&&delta.from_ms==-3000&&delta.from_epoch_ms==epoch+31000);
    assert(!charge_counter_step(&restored,true,&i).to_ms);
    /* A dated checkpoint waits for network time. An undated checkpoint can
       only recover the interval reliably observed after the new boot. */
    restored=(charge_counter_t){.saved=counter.saved,.restored=true};
    i=input(1000,95);i.epoch_ms=0;
    assert(!charge_counter_step(&restored,true,&i).to_ms&&restored.restored);
    i=input(7000,120);i.epoch_ms=epoch+41000;
    delta=charge_counter_step(&restored,true,&i);
    assert(delta.wh==30&&delta.gap&&delta.from_epoch_ms==epoch+31000);
    restored=(charge_counter_t){.saved=counter.saved,.restored=true};restored.saved.epoch_ms=0;
    i=input(1000,100);i.epoch_ms=0;
    delta=charge_counter_step(&restored,true,&i);
    assert(!delta.wh&&delta.gap&&restored.rejected==1);
    i=input(5000,100);i.epoch_ms=epoch+39000;
    assert(!charge_counter_step(&restored,true,&i).to_ms);
    i=input(11000,130);i.epoch_ms=epoch+45000;
    delta=charge_counter_step(&restored,true,&i);
    assert(delta.wh==30&&delta.from_epoch_ms==epoch+35000&&delta.to_epoch_ms==epoch+45000);
    /* A gap that ends on an unchanged reading stays marked until the next increment. */
    i=input(33000,90);i.fresh=false;charge_counter_step(&counter,true,&i);
    assert(!step(&counter,34000,90).to_ms);
    delta=step(&counter,35000,100);assert(delta.gap&&delta.wh==10);
    /* An old, flat session cannot supply headroom to the next transaction. */
    for(int64_t ms=36000;ms<=45000;ms+=1000)assert(!step(&counter,ms,100).to_ms);
    i=input(46000,100);i.identity="T2";
    delta=charge_counter_step(&counter,true,&i);
    assert(delta.new_session&&!delta.wh&&counter.rejected==1&&delta.from_ms==45000);
    /* A vehicle which stays connected overnight must not smear the first
       increment after its pause across the preceding idle period. */
    for(int64_t ms=47000;ms<=350000;ms+=1000){
        i=input(ms,100);i.identity="T2";i.paused=true;charge_counter_step(&counter,true,&i);
    }
    i=input(351000,103);i.identity="T2";delta=charge_counter_step(&counter,true,&i);
    assert(delta.wh==3&&delta.from_ms==350000&&!delta.gap);
}
int main(void){
 batched_readings();
 charge_counter_t c={0};charge_counter_input_t i=input(1000,0);i.idle=true;i.present=false;charge_counter_step(&c,true,&i);
 charge_counter_delta_t d=step(&c,6000,10);assert(d.wh==10&&d.new_session&&c.ready);
 assert(step(&c,6000,10).wh==0&&c.ready);assert(step(&c,11000,25).wh==15);
 i=input(16000,25);i.fresh=false;assert(charge_counter_step(&c,true,&i).wh==0&&!c.ready);
 d=step(&c,31000,60);assert(d.wh==35&&d.gap);assert(step(&c,36000,5).wh==0&&c.resets==1);assert(step(&c,41000,15).wh==10);
 charge_counter_t restored={.saved=c.saved,.restored=true};i=input(1000,40);i.epoch_ms=epoch+51000;d=charge_counter_step(&restored,true,&i);assert(d.wh==25&&d.gap);
 restored=(charge_counter_t){.saved=c.saved,.restored=true};i.epoch_ms=0;assert(charge_counter_step(&restored,true,&i).wh==0&&restored.restored);i.sample_ms=i.now_ms=2000;i.epoch_ms=epoch+52000;assert(charge_counter_step(&restored,true,&i).wh==25);
 i=input(46000,10000);assert(charge_counter_step(&c,true,&i).wh==0&&c.rejected==1);assert(step(&c,51000,10010).wh==10);
 i=input(56000,3);i.identity="T2";d=charge_counter_step(&c,true,&i);assert(d.wh==3&&d.new_session);
 i=input(61000,4);i.identity="";assert(charge_counter_step(&c,true,&i).wh==0&&!c.ready);
 charge_counter_t first={0};assert(step(&first,1000,20000).wh==0);assert(step(&first,6000,20010).wh==10); /* No import of an already counted pre-boot session. */
 energy_t e={.primary_metered=true};double powers[2]={11000,11000};int64_t expiry[2]={20000,20000};
 energy_step(&e,1000,epoch+1000,20261029,epoch,powers,expiry);energy_step(&e,2000,epoch+2000,20261029,epoch,powers,expiry);
 assert(e.store.total_wh[0]==0&&e.store.total_wh[1]>3);energy_add_metered(&e,1000,6000,epoch-2000,epoch+3000,20261029,epoch,10);
 assert(e.store.total_wh[0]==10&&fabs(day(&e,20261028)-4)<.001&&fabs(day(&e,20261029)-6)<.001);
 sessions_t s;sessions_init(&s);sessions_meter_mode(&s,true,false);
 for(int64_t ms=1000;ms<=6000;ms+=1000)sessions_step(&s,ms,epoch+ms,20261029,7200,ms+10000,3600,ms+10000,.25f,.08f);
 sessions_add_metered(&s,6000,epoch+6000,20261029,20,false);const charge_session_t *r=&s.pending_session;assert(s.pending_active&&!s.store.count&&fabs(r->grid_wh-10)<.001&&fabs(r->solar_wh-10)<.001);
 sessions_add_metered(&s,11000,epoch+11000,20261029,30,true);assert(fabs(r->grid_wh+r->solar_wh-50)<.001&&(r->flags&SESSION_METER_GAP));
 sessions_add_metered(&s,12000,epoch+12000,20261029,949,false);assert(!s.store.count);sessions_add_metered(&s,13000,epoch+13000,20261029,1,false);assert(s.store.count==1&&session_recorded(sessions_recent(&s.store,0)));
 sessions_meter_mode(&s,true,true);sessions_add_metered(&s,16000,epoch+16000,20261029,5,false);assert(s.store.count==1&&s.pending_active&&fabs(s.pending_session.grid_wh-5)<.001);
 sessions_init(&s);sessions_meter_mode(&s,true,false);sessions_step(&s,1000,epoch+1000,20261029,7200,20000,0,20000,.25f,.08f);sessions_add_metered(&s,1000,epoch+1000,20261029,1,false);
 sessions_step(&s,2000,epoch+2000,20261029,110,20000,0,20000,.25f,.08f);
 for(int64_t ms=3000;ms<=303000;ms+=1000)sessions_step(&s,ms,epoch+ms,20261029,110,ms+10000,0,ms+10000,.25f,.08f);
 assert(!s.store.active_slot&&!s.pending_active&&!s.store.count&&s.pending_session.end_epoch==(uint32_t)((epoch+2000)/1000)); /* Meter noise cannot extend a stopped charge all night. */
 charge_counter_t soak={0};step(&soak,1000,0);double sum=0;for(unsigned j=1;j<=100000;j++){d=step(&soak,1000+(int64_t)j*5000,j);sum+=d.wh;assert(d.wh==1&&isfinite(sum));}assert(sum==100000);
 puts("PASS: counter deltas, duplicate polls, gaps, resets, session changes, checkpoint restart, jump rejection, midnight split, exact session kWh and 100000-sample soak");
}
