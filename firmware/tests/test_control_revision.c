#include "ems_core.h"
#include "shell_http_runtime.h"
#include "evcc_bridge.h"
static shell_http_runtime_t http_regulator;
static manual_report_filter_t manual_filter;
#include "cJSON.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONFIG_TEE_HTTP_CONTROL_TRIAL 1
#define pdTRUE 1
typedef int esp_err_t;
enum {ESP_OK=0,ESP_ERR_INVALID_ARG=1,ESP_ERR_TIMEOUT,ESP_ERR_INVALID_STATE};
enum {ESP_ERR_NVS_REMOVE_FAILED=0x1108};
enum {PHASE_READY,PHASE_STOPPING,PHASE_SETTLING,PHASE_FAULT,PLAN_OFF};
static settings_t settings,saved_settings,last_saved;
static unsigned config_writes;
static bool fail_config_write,stop_during_save,plan_during_save,fail_old_blob_removal;
static bool terms_accepted=true,evcc_configuring,phase_mqtt_saving;
static bool battery_use,battery_start_use,restarting,ota_in_progress,phase_test_active,phase_config_saving;
static bool phase_shelly_uncertain,phase_shelly_pending,phase_mqtt_pending,phase_mqtt_known,phase_idle_inhibit;
static bool plan_dirty,backup_in_progress,contact_gpio_ready=true,plug_autostart_running;
static int64_t phase_idle_unplugged_at;
static uint32_t evcc_poll_generation;
static int64_t phase_attempt_at,phase_no_load_since;
static int phase_state=PHASE_READY,phase_goal,plan_phase,maintenance_flash_lock;
static uint32_t plan_revision;
static int64_t phase_stop_at,phase_zero_at,phase_move_at,phase_hold_until,house_power_at,actual_at,pv_at;
static float house_power_w;
static evcc_control_t evcc_control;
static charge_guard_t charge_guard;
static struct {bool active;} charge_plan,vehicle_plan;
static struct {bool stable;} mode_contact,evu_contact;
static struct {bool started,active;int remaining_ms;} battery_buffer;
static struct {int value;} wallbox_meter_hold;
static struct {uint32_t sequence;} event_log;
static unsigned lock_depth,restores,transitions,stop_events,change_events;
static bool inject_operator_stop,wired_backup_armed;
static void lock_state(void){
    assert(!lock_depth++);
    /* Model an operator command after observation but before mutation lock. */
    if(inject_operator_stop){event_log.sequence++;settings.enabled=false;inject_operator_stop=false;}
}
#define LOCK() lock_state()
#define UNLOCK() assert(lock_depth--==1)
static uint32_t calendar(int64_t *epoch,int64_t *midnight){*epoch=*midnight=0;return 0;}
static int64_t now_ms(void){return 1000;}
static float target_locked(int64_t now){(void)now;assert(lock_depth);return settings.enabled?settings.manual_current_a:0;}
static bool phase_can_unlock_locked(int64_t now){(void)now;return true;}
static bool restart_pending(void){return false;}
static void restore_control_memory_locked(int64_t a,int64_t b,bool c){(void)a;(void)b;(void)c;assert(lock_depth);restores++;}
static void phase_test_end_locked(void){phase_test_active=false;}
static bool phase_shelly_remote(void){return false;}
static bool phase_mqtt_remote(void){return false;}
static unsigned phase_observed(void){return 3;}
static int64_t house_meter_ttl(void){return 5000;}
static int64_t wallbox_meter_ttl(void){return 5000;}
static float pv_available_current_locked(int64_t now,float watts){(void)now;(void)watts;return 0;}
static void mode_transition_locked(control_mode_t mode,float target,int64_t now){(void)mode;(void)target;(void)now;assert(lock_depth);transitions++;}
static void event_locked(const char *reason){
    assert(lock_depth);event_log.sequence++;
    if(!strcmp(reason,"user_stop"))stop_events++;
    else if(!strcmp(reason,"control_changed"))change_events++;
}
static int ticks(int x){return x;}
static int xSemaphoreTake(int semaphore,int timeout){(void)semaphore;(void)timeout;return pdTRUE;}
static void xSemaphoreGive(int semaphore){(void)semaphore;}
static bool save_control_memory(bool force){(void)force;return true;}
static esp_err_t save_config(const settings_t *s){
    assert(!lock_depth);config_writes++;
    if(fail_config_write)return -1;
    if(stop_during_save){settings.enabled=false;settings.mode=MODE_OFF;}
    if(plan_during_save)charge_plan.active=true;
    last_saved=*s;
    return fail_old_blob_removal?ESP_ERR_NVS_REMOVE_FAILED:ESP_OK;
}
#include "control_revision_actual.inc"

static bool last_mode_conflict;
static bool control(const char *text){
    last_mode_conflict=false;
    cJSON *o=cJSON_Parse(text);assert(o);bool ok=apply_control(o,&last_mode_conflict);cJSON_Delete(o);assert(!lock_depth);return ok;
}
static esp_err_t choose(const char *text){
    cJSON *o=cJSON_Parse(text);assert(o);esp_err_t result=select_dashboard_mode(o);cJSON_Delete(o);
    assert(!lock_depth);return result;
}
static void fixture(void){
    settings_defaults(&settings);settings.mode=MODE_MANUAL;settings.enabled=false;
    strcpy(settings.shell_setup_host,"192.0.2.65");
    settings.manual_current_a=10;settings.fixed_charge_phases=settings.manual_phases=settings.charge_phases=3;
    saved_settings=settings;config_writes=0;fail_config_write=stop_during_save=plan_during_save=false;
    plug_autostart_running=false;
    event_log.sequence=42;restores=transitions=stop_events=change_events=0;
    inject_operator_stop=false;wallbox_meter_hold.value=123;
}
static void unchanged(const settings_t *before,unsigned revision){
    assert(!memcmp(before,&settings,sizeof(settings))&&event_log.sequence==revision);
    assert(!restores&&!transitions&&!stop_events&&!change_events&&wallbox_meter_hold.value==123);
}
static void shell_observation(const char *connector,int64_t now,int64_t *unplugged_at,uint32_t *poll_generation){
    if(*poll_generation!=evcc_poll_generation){*unplugged_at=0;*poll_generation=evcc_poll_generation;}
    char json[384];snprintf(json,sizeof(json),"{\"connectors\":[%s]}",connector);
    evcc_shell_t sample;assert(evcc_shell_parse(json,&sample));
    LOCK();
    plug_autostart_unplug_locked(&sample,now);
    plug_autostart_on_sample_locked(unplugged_at,&sample,now);
    UNLOCK();
}
static void plug_autostart_locked(int64_t now){
    int64_t previous_idle=now-1;
    evcc_shell_t plugged={.state='B',.http_control={.pilot_valid=true,.pilot_a=0}};
    plug_autostart_on_sample_locked(&previous_idle,&plugged,now);
}
int main(void){
    /* NVS can finish the new blob before failing to remove the old one.
       The selected mode recovered at boot may then differ from live RAM. */
    fixture();settings.basic_mode=saved_settings.basic_mode=false;
    settings.zero_feed_enabled=saved_settings.zero_feed_enabled=true;
    fail_old_blob_removal=true;
    assert(choose("{\"preferred_mode\":\"pv\"}")==ESP_ERR_NVS_REMOVE_FAILED);
    settings_t rebooted;
    assert(settings_decode(&last_saved,sizeof(last_saved),&rebooted));
    assert(rebooted.plug_autostart_mode==MODE_PV&&!rebooted.enabled);
    assert(settings.plug_autostart_mode==MODE_MANUAL&&!settings.enabled);
    fail_config_write=true;fail_old_blob_removal=false;
    assert(choose("{\"preferred_mode\":\"manual\"}")==ESP_ERR_NVS_REMOVE_FAILED);
    fail_config_write=false;
    assert(choose("{\"preferred_mode\":\"manual\"}")==ESP_OK&&config_writes==3);
    assert(settings_decode(&last_saved,sizeof(last_saved),&rebooted));
    assert(rebooted.plug_autostart_mode==MODE_MANUAL&&!rebooted.enabled);
    assert(choose("{\"preferred_mode\":\"manual\"}")==ESP_OK&&config_writes==3);
    const char *empty="{\"id\":1,\"status\":\"ON\",\"chargingRate\":\"Charging rate: 0kw 3 phase [0A pf ] \"}";
    const char *connected="{\"id\":1,\"status\":\"ON\",\"transaction\":{\"status\":\"CHARGING\",\"statusCar\":\"idle\"}}";
    int64_t unplugged_at=0;uint32_t poll_generation=0;
    const char *choose_pv="{\"preferred_mode\":\"pv\"}",*choose_manual="{\"preferred_mode\":\"manual\"}";
    fixture();settings.basic_mode=saved_settings.basic_mode=false;settings.zero_feed_enabled=saved_settings.zero_feed_enabled=true;
    settings.mode=MODE_OFF;
    shell_observation(empty,1000,&unplugged_at,&poll_generation);
    assert(choose(choose_pv)==ESP_OK&&settings.mode==MODE_OFF&&!settings.enabled&&!transitions);
    assert(config_writes==1&&last_saved.plug_autostart_mode==MODE_PV&&saved_settings.plug_autostart_mode==MODE_PV);
    assert(choose(choose_pv)==ESP_OK&&config_writes==1);
    assert(choose("{\"preferred_mode\":\"pv\",\"enabled\":true}")==ESP_ERR_INVALID_ARG);
    assert(choose("{\"preferred_mode\":\"pv\",\"preferred_mode\":\"manual\"}")==ESP_ERR_INVALID_ARG);
    shell_observation(connected,2000,&unplugged_at,&poll_generation);
    assert(settings.enabled&&settings.mode==MODE_PV&&plug_autostart_running);
    /* A deliberate change of running mode retries after a no-load attempt.
       Repeated selections and failed writes must leave the retry blocked. */
    phase_idle_inhibit=true;phase_idle_unplugged_at=1800;phase_hold_until=9000;
    assert(choose(choose_pv)==ESP_OK&&phase_idle_inhibit);
    fail_config_write=true;assert(choose(choose_manual)!=ESP_OK);
    assert(settings.mode==MODE_PV&&settings.plug_autostart_mode==MODE_PV&&phase_idle_inhibit);
    fail_config_write=false;assert(choose(choose_manual)==ESP_OK);
    assert(settings.enabled&&settings.mode==MODE_MANUAL&&plug_autostart_running&&transitions==2);
    assert(!phase_idle_inhibit&&!phase_idle_unplugged_at&&!phase_hold_until);
    stop_during_save=true;assert(choose(choose_pv)==ESP_OK);
    assert(!settings.enabled&&settings.mode==MODE_OFF&&settings.plug_autostart_mode==MODE_PV&&transitions==2);
    stop_during_save=false;settings.enabled=true;settings.mode=MODE_PV;plan_during_save=true;
    assert(choose(choose_manual)==ESP_OK&&charge_plan.active&&settings.mode==MODE_PV&&settings.enabled);
    assert(choose(choose_pv)==ESP_ERR_INVALID_STATE);charge_plan.active=false;
    evcc_control.configured=true;assert(choose(choose_pv)==ESP_ERR_INVALID_STATE);evcc_control.configured=false;
    settings.external_mode_input_enabled=true;assert(choose(choose_pv)==ESP_ERR_INVALID_STATE);
    settings.enabled=false;settings.mode=MODE_OFF;mode_contact.stable=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(settings.mode==MODE_PV&&settings.enabled&&settings.plug_autostart_mode==MODE_MANUAL);
    settings.enabled=false;settings.mode=MODE_OFF;contact_gpio_ready=false;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled);
    contact_gpio_ready=true;mode_contact.stable=false;
    fixture();assert(choose(choose_pv)==ESP_ERR_INVALID_STATE&&!config_writes);
    assert(choose("{\"preferred_mode\":\"off\"}")==ESP_ERR_INVALID_ARG&&!config_writes);
    assert(choose(choose_manual)==ESP_OK&&!config_writes);
    puts("PASS: stored dashboard mode while stopped and charging, plug edge, write failure, concurrent stop/plan, evcc and external mode input");
    fixture();assert(settings.plug_autostart_enabled);settings.shell_setup_host[0]=0;
    shell_observation(empty,100,&unplugged_at,&poll_generation);
    shell_observation(connected,200,&unplugged_at,&poll_generation);assert(!settings.enabled&&!unplugged_at);
    settings.shell_limits_auto=true;
    shell_observation(connected,1000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    shell_observation(empty,2000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    shell_observation(connected,3000,&unplugged_at,&poll_generation);assert(settings.enabled&&plug_autostart_running);
    assert(control("{\"enabled\":false}"));
    shell_observation(connected,4000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    shell_observation(connected,5000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    shell_observation(empty,6000,&unplugged_at,&poll_generation);
    shell_observation(connected,7000,&unplugged_at,&poll_generation);assert(settings.enabled&&plug_autostart_running);
    shell_observation(empty,8000,&unplugged_at,&poll_generation);assert(!settings.enabled&&!plug_autostart_running);
    assert(control("{\"mode\":\"off\"}")); /* Stop also cancels a prior confirmed empty reading. */
    shell_observation(connected,9000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    const char *zero_pilot="{\"id\":1,\"status\":\"ON\",\"limit\":{\"current\":0},\"transaction\":{\"status\":\"CHARGING\",\"statusCar\":\"idle\"}}";
    settings.plug_autostart_mode=MODE_MANUAL;settings.shell_http_control_enabled=true;
    shell_observation(empty,10000,&unplugged_at,&poll_generation);
    shell_observation(connected,11000,&unplugged_at,&poll_generation);assert(!settings.enabled&&!http_regulator.control.fault);
    shell_observation(zero_pilot,12000,&unplugged_at,&poll_generation);assert(settings.enabled);
    shell_observation(empty,13000,&unplugged_at,&poll_generation);assert(!settings.enabled);
    shell_observation(connected,14000,&unplugged_at,&poll_generation);
    shell_observation(zero_pilot,13000+EVCC_SHELL_TTL_MS,&unplugged_at,&poll_generation);assert(!settings.enabled);
    evcc_poll_generation=0;
    fixture();settings.plug_autostart_enabled=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(settings.enabled&&settings.mode==MODE_MANUAL&&transitions==1);
    LOCK();plug_autostart_locked(2000);UNLOCK();assert(transitions==1);
    assert(control("{\"enabled\":false}"));assert(!settings.enabled&&evcc_poll_generation==1);
    assert(control("{\"battery_use\":false}"));assert(evcc_poll_generation==1);
    evcc_shell_t disconnected={.state='A',.unplugged=true},unknown={.state='?'};
    fixture();settings.plug_autostart_enabled=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(plug_autostart_running);
    settings.plug_autostart_enabled=false; /* turn off future starts while charging */
    LOCK();plug_autostart_unplug_locked(&unknown,2000);UNLOCK();assert(settings.enabled);
    LOCK();plug_autostart_unplug_locked(&disconnected,3000);UNLOCK();assert(!settings.enabled&&!plug_autostart_running);
    LOCK();plug_autostart_locked(4000);UNLOCK();assert(!settings.enabled);
    assert(control("{\"enabled\":true,\"mode\":\"manual\"}")); /* manual request remains armed */
    LOCK();plug_autostart_unplug_locked(&disconnected,5000);UNLOCK();assert(settings.enabled);
    fixture();settings.plug_autostart_enabled=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();charge_plan.active=true;
    LOCK();plug_autostart_unplug_locked(&disconnected,2000);UNLOCK();
    assert(settings.enabled&&charge_plan.active&&!plug_autostart_running);charge_plan.active=false;

    fixture();settings.plug_autostart_enabled=true;settings.plug_autostart_mode=MODE_PV;
    settings.basic_mode=false;settings.zero_feed_enabled=false;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled);
    settings.zero_feed_enabled=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(settings.enabled&&settings.mode==MODE_PV);
    fixture();settings.plug_autostart_enabled=true;settings.evu_input_enabled=true;evu_contact.stable=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled);evu_contact.stable=false;
    charge_guard.latched=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled&&charge_guard.latched);charge_guard.latched=false;
    phase_state=PHASE_FAULT;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled&&phase_state==PHASE_FAULT);phase_state=PHASE_READY;
    charge_plan.active=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled&&charge_plan.active);charge_plan.active=false;
    evcc_control.configured=true;
    LOCK();plug_autostart_locked(1000);UNLOCK();assert(!settings.enabled);evcc_control.configured=false;

    /* A second browser may have committed PV after this dashboard rendered
       its Manual start button or while its positive power slider was held. */
    fixture();settings.basic_mode=saved_settings.basic_mode=false;settings.zero_feed_enabled=saved_settings.zero_feed_enabled=true;
    settings.mode=MODE_OFF;
    assert(choose(choose_pv)==ESP_OK);
    assert(!control("{\"enabled\":true,\"mode\":\"manual\",\"current_a\":13,\"expected_preferred_mode\":\"manual\"}")&&last_mode_conflict);
    assert(!control("{\"enabled\":true,\"mode\":\"manual\",\"current_a\":13,\"expected_preferred_mode\":\"pv\"}")&&last_mode_conflict);
    assert(!settings.enabled && settings.mode==MODE_OFF && settings.manual_current_a==10);
    charge_plan.active=true;
    assert(!control("{\"enabled\":true,\"mode\":\"pv\",\"expected_preferred_mode\":\"pv\"}")&&last_mode_conflict);
    assert(charge_plan.active&&!settings.enabled);charge_plan.active=false;
    assert(control("{\"enabled\":true,\"mode\":\"pv\",\"expected_preferred_mode\":\"pv\"}"));
    assert(control("{\"enabled\":false,\"mode\":\"off\"}"));
    settings.external_mode_input_enabled=true;mode_contact.stable=false;
    assert(!control("{\"enabled\":true,\"mode\":\"pv\",\"expected_preferred_mode\":\"pv\"}")&&last_mode_conflict);
    assert(control("{\"enabled\":true,\"mode\":\"manual\",\"current_a\":13,\"expected_preferred_mode\":\"pv\"}"));
    assert(control("{\"enabled\":false}"));settings.external_mode_input_enabled=false;
    assert(!control("{\"enabled\":true,\"mode\":\"manual\",\"expected_preferred_mode\":null}"));
    assert(!control("{\"enabled\":true,\"mode\":\"pv\",\"expected_preferred_mode\":\"pv\",\"expected_preferred_mode\":\"pv\"}"));
    fixture();assert(control("{\"enabled\":true,\"current_a\":12,\"expected_event_sequence\":42}"));
    assert(settings.enabled&&settings.manual_current_a==12&&event_log.sequence==43&&change_events==1);
    fixture();settings_t before=settings;
    assert(!control("{\"enabled\":true,\"current_a\":12,\"expected_event_sequence\":41}"));unchanged(&before,42);
    /* A rejected guarded Stop also has no partial side effects; the fallback
       is a plain Stop with no expectation and must remain available. */
    fixture();settings.enabled=true;before=settings;
    assert(!control("{\"enabled\":false,\"expected_event_sequence\":41}"));unchanged(&before,42);
    assert(control("{\"enabled\":false}"));assert(!settings.enabled&&event_log.sequence==43&&stop_events==1);
    fixture();settings.enabled=true;inject_operator_stop=true;
    assert(!control("{\"enabled\":true,\"current_a\":12,\"expected_event_sequence\":42}"));
    assert(!settings.enabled&&settings.manual_current_a==10&&event_log.sequence==43&&!restores&&!change_events);
    const char *invalid[]={
        "{\"enabled\":true,\"expected_event_sequence\":null}",
        "{\"enabled\":true,\"expected_event_sequence\":true}",
        "{\"enabled\":true,\"expected_event_sequence\":\"42\"}",
        "{\"enabled\":true,\"expected_event_sequence\":-1}",
        "{\"enabled\":true,\"expected_event_sequence\":42.5}",
        "{\"enabled\":true,\"expected_event_sequence\":4294967296}",
        "{\"enabled\":true,\"expected_event_sequence\":1e999}",
        "{\"enabled\":true,\"expected_event_sequence\":42,\"expected_event_sequence\":43}"
    };
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++){
        fixture();before=settings;assert(!control(invalid[i]));unchanged(&before,42);
    }
    fixture();event_log.sequence=UINT32_MAX;
    assert(control("{\"enabled\":false,\"expected_event_sequence\":4294967295}"));
    assert(!settings.enabled&&event_log.sequence==0&&stop_events==1);
    puts("PASS: actual control mutation checks revision atomically; stale/invalid requests preserve state; unconditional Stop remains available");
}
