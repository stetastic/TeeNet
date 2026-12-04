#include "json_owned.h"
/* One background worker: Shell configuration and optional vehicle status.
   Normal control never uses chargingRate. The private trial logs its delayed
   scalar while regulating only from the HTTP pilot limit. */
#include "shell_search_schedule.h"
static int shell_read_snapshot(const char *host,float *grid,float *maximum,evcc_shell_t *sample) {
    char url[112];int n=snprintf(url,sizeof(url),"http://%s:12800/user/status",host);
    if(n<=0 || (size_t)n>=sizeof(url))return 0;
    char *body=malloc(6144);if(!body)return 0;
    int code=http_get_body_mode(url,body,6144,5000,true);
    if(code==200) {
        if(!shell_limits_parse(body,grid,maximum))*grid=*maximum=0;
        if(sample && !evcc_shell_parse(body,sample))strcpy(sample->reason,"invalid_json");
    }
    free(body);return code;
}
static int shell_read_limits(const char *host,float *grid,float *maximum) {
    int code=shell_read_snapshot(host,grid,maximum,NULL);
    return code==200 && *maximum==0?422:code;
}
static void shell_scan_task(void *arg) {
    (void)arg;esp_netif_ip_info_t info;
    esp_netif_t *station=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    bool partial=false;
    if(station && esp_netif_get_ip_info(station,&info)==ESP_OK && info.ip.addr) {
        uint32_t local=ntohl(info.ip.addr),mask=ntohl(info.netmask.addr);
        uint32_t first=(local&mask)+1,last=(local&mask)|~mask;
        if(last-first>512){first=(local&0xffffff00)+1;last=(local&0xffffff00)+255;partial=true;}
        int64_t deadline=now_ms()+120000;
        for(uint32_t ip=first;ip<last;ip++) {
            LOCK();bool stop=!wifi_online || restarting || ota_in_progress || now_ms()>deadline;
            shell_scan_progress=(ip-first)*100/(last-first);UNLOCK();
            if(stop){partial=true;break;}
            if(ip==local || !meter_port_open_wait(ip,12800,900))continue;
            char host[sizeof(shell_found_host[0])];snprintf(host,sizeof(host),"%u.%u.%u.%u",(unsigned)(ip>>24),(unsigned)((ip>>16)&255),(unsigned)((ip>>8)&255),(unsigned)(ip&255));
            float grid,maximum;if(shell_read_limits(host,&grid,&maximum)!=200)continue;
            LOCK();unsigned index=shell_found_count;
            if(index<4){strcpy(shell_found_host[index],host);shell_found_grid[index]=grid;shell_found_max[index]=maximum;shell_found_count++;}
            UNLOCK();
        }
    }else partial=true;
    LOCK();shell_scan_partial=partial;shell_scan_progress=100;shell_scan_running=false;UNLOCK();
    vTaskDelete(NULL);
}
static bool shell_scan_start(void) {
    LOCK();bool ready=wifi_online && !restarting && !ota_in_progress && !shell_scan_running &&
        !shelly_scan_running && !meter_preview.running && !huawei_scan_running && !huawei_preview_running;
    if(ready){shell_scan_running=true;shell_scan_progress=shell_found_count=0;shell_scan_partial=false;}UNLOCK();
    if(!ready)return false;
    if(xTaskCreate(shell_scan_task,"shell_scan",6144,NULL,3,NULL)!=pdPASS){LOCK();shell_scan_running=false;UNLOCK();return false;}
    return true;
}
static esp_err_t shell_scan_get(httpd_req_t *req) {
    cJSON *o=cJSON_CreateObject();if(!o)return send_json(req,NULL);
    LOCK();cJSON_AddBoolToObject(o,"running",shell_scan_running);cJSON_AddBoolToObject(o,"partial",shell_scan_partial);
    cJSON_AddNumberToObject(o,"progress",shell_scan_progress);cJSON *rows=cJSON_AddArrayToObject(o,"devices");
    for(unsigned i=0;i<shell_found_count;i++){
        cJSON *row=cJSON_CreateObject();cJSON_AddStringToObject(row,"host",shell_found_host[i]);
        cJSON_AddNumberToObject(row,"grid_limit_a",shell_found_grid[i]);cJSON_AddNumberToObject(row,"max_charge_a",shell_found_max[i]);json_add_owned_to_array(rows,row);
    }UNLOCK();return send_json(req,o);
}
static esp_err_t shell_scan_post(httpd_req_t *req) {
    if(!authorized(req))return ESP_OK;
    if(!shell_scan_start())return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Suche nicht verfuegbar; WLAN oder laufende Suche pruefen.");
    return shell_scan_get(req);
}
static void plug_autostart_on_sample_locked(int64_t *unplugged_at,const evcc_shell_t *sample,int64_t now) {
    int64_t previous_idle=*unplugged_at;
    bool configured=settings.plug_autostart_enabled && (settings.shell_limits_auto || settings.shell_setup_host[0]);
    if(!shell_plug_edge(unplugged_at,configured && !evcc_control.configured?sample:NULL,now))return;
    if(settings.enabled || !terms_accepted || evcc_configuring || charge_plan.active || vehicle_plan.active ||
       backup_in_progress || restart_pending() || restarting || ota_in_progress ||
       phase_test_active || phase_config_saving || phase_mqtt_saving || phase_state==PHASE_FAULT ||
       charge_guard_blocked(&charge_guard,now) || (settings.shell_http_control_enabled && http_regulator.control.fault))return;
    if(settings.evu_input_enabled && (!contact_gpio_ready || (evu_contact.stable && settings.evu_limit_a<=0)))return;
    control_mode_t mode=settings.plug_autostart_mode;
    if(settings.external_mode_input_enabled){
        if(!contact_gpio_ready)return;
        mode=mode_contact.stable?MODE_PV:MODE_MANUAL;
    }
    if(mode==MODE_PV){
        if(settings.basic_mode || !settings.zero_feed_enabled)return;
    }else if(mode==MODE_MANUAL){
        if(settings.manual_current_a<settings.min_charge_a)return;
    }else return;
    /* A connected Shell may publish its first pilot one poll later. Keep only
       the original idle timestamp so a missing pilot cannot extend this edge. */
    if(settings.shell_http_control_enabled && !shell_http_trial_fresh(&sample->http_control,now,now)){
        *unplugged_at=previous_idle;return;
    }
    if(mode==MODE_MANUAL){
        settings.manual_current_a=fminf(settings.max_charge_a,fmaxf(settings.manual_current_a,
            manual_minimum_current_a(&settings,settings.manual_phases)));
    }

    int64_t epoch,midnight;
    uint32_t date=calendar(&epoch,&midnight);
    restore_control_memory_locked(now,date?epoch:0,true);
    control_mode_t previous=settings.mode;
    settings.mode=mode;settings.enabled=true;plug_autostart_running=true;
    phase_idle_inhibit=false;phase_idle_unplugged_at=0;
    phase_attempt_at=phase_no_load_since=0;
    memset(&wallbox_meter_hold,0,sizeof(wallbox_meter_hold));
    memset(&http_regulator,0,sizeof(http_regulator));
    memset(&manual_filter,0,sizeof(manual_filter));
    mode_transition_locked(previous,0,now);
    event_locked("plug_autostart");
}
static void plug_autostart_unplug_locked(const evcc_shell_t *sample,int64_t now) {
    if(!plug_autostart_running)return;
    if(!settings.enabled || evcc_control.configured || charge_plan.active || vehicle_plan.active){
        plug_autostart_running=false;return;
    }
    if(!sample->unplugged || now<=0)return;
    control_mode_t previous=settings.mode;
    plug_autostart_running=false;
    settings.enabled=false;settings.mode=MODE_OFF;wired_backup_armed=false;
    phase_idle_unplugged_at=0;
    memset(&wallbox_meter_hold,0,sizeof(wallbox_meter_hold));
    mode_transition_locked(previous,0,now);
    event_locked("plug_removed");
}
static void shell_limits_task(void *arg) {
    (void)arg;int64_t next_read=0,next_vehicle=0,next_search=0;unsigned failures=0,vehicle_failures=0,search_attempts=0;
    uint32_t generation=UINT32_MAX;
    bool previous_limits=false;char previous_host[64]="",vehicle_host[64]="";
    int64_t unplugged_at=0;
    while(true) {
        LOCK();bool available=wifi_online && !restarting && !ota_in_progress;
        bool evcc=evcc_control.configured,limits=settings.shell_limits_auto,http_control=settings.shell_http_control_enabled;
        uint32_t turn=evcc_poll_generation;
        char configured_host[64];strcpy(configured_host,settings.shell_setup_host);
        char host[64];strcpy(host,shell_active_host[0]?shell_active_host:settings.shell_setup_host);
        if((!host[0] || failures>=3) && shell_found_count==1){strcpy(host,shell_found_host[0]);}
        if(evcc)strcpy(host,evcc_host);
        bool profiles=vehicles.enabled;bool vehicle=(evcc||limits||profiles||plug_autostart_running||configured_host[0])&&host[0];
        UNLOCK();
        if(turn!=generation){generation=turn;next_vehicle=0;vehicle_failures=0;unplugged_at=0;}
        if(limits!=previous_limits || strcmp(configured_host,previous_host)){
            previous_limits=limits;strcpy(previous_host,configured_host);next_read=next_vehicle=next_search=0;
            failures=vehicle_failures=search_attempts=0;
        }
        int64_t now=now_ms();
        bool limits_due=limits && now>=next_read,vehicle_due=vehicle && now>=next_vehicle;
        if(available && host[0] && (limits_due || vehicle_due)) {
            float grid=0,maximum=0;evcc_shell_t sample={.state='?',.reason="http_error"};
            int code=shell_read_snapshot(host,&grid,&maximum,vehicle?&sample:NULL);
            LOCK();float capped=fminf(16,maximum);
            bool valid=code==200 && grid>=capped && capped>=settings.min_charge_a;
            bool same=turn==evcc_poll_generation;
            bool same_limits=same && settings.shell_limits_auto==limits && !strcmp(settings.shell_setup_host,configured_host);
            bool same_vehicle=same && ((evcc && evcc_control.configured && !strcmp(host,evcc_host)) ||
                (!evcc && ((limits && settings.shell_limits_auto)||(profiles&&vehicles.enabled)||plug_autostart_running||configured_host[0]) && !strcmp(settings.shell_setup_host,configured_host)));
            if(vehicle && same_vehicle) {
                int64_t sample_at=code==200?now_ms():0;
                if(strcmp(vehicle_host,host)){strcpy(vehicle_host,host);unplugged_at=0;phase_idle_unplugged_at=0;}
                bool idle=settings.shell_http_control_enabled&&telemetry_http_idle(sample.state,sample.raw,
                    sample.session.present,sample.http_control.current_valid,sample.http_control.current_a);
                telemetry_idle_sample(&telemetry_shell_idle,evcc_shell_at,sample_at,EVCC_SHELL_TTL_MS,
                                      settings.enabled||evcc_control.enabled,idle);
                evcc_shell=sample;evcc_shell_http_code=code;
                evcc_shell_at=sample_at;
                plug_autostart_unplug_locked(&sample,sample_at);
                plug_autostart_on_sample_locked(&unplugged_at,&sample,sample_at);
                http_transport_step_locked(now_ms());
#if CONFIG_TEE_HTTP_CONTROL_TRIAL
                if(code==200)trial_http_sequence++;
#endif
                vehicle_failures=code==200?0:vehicle_failures+1;
            }
            if(limits_due && same_limits)shell_limits_code=valid?200:code==200?422:code;
            if(limits_due && same_limits && valid) {
                bool changed=settings.grid_limit_a!=grid || settings.max_charge_a!=capped;
                shell_connector_max_a=maximum;
                settings.grid_limit_a=grid;settings.max_charge_a=capped;
                settings.manual_current_a=fminf(settings.manual_current_a,capped);
                if(changed){memset(&manual_filter,0,sizeof(manual_filter));memset(&current_calibration,0,sizeof(current_calibration));}
                strcpy(shell_active_host,host);shell_grid_a=grid;shell_max_a=capped;shell_limits_at=now_ms();failures=search_attempts=0;next_search=0;
            }else if(limits_due && same_limits)failures++;
            UNLOCK();
            if(limits_due)next_read=now_ms()+(valid?300000:30000);
            if(vehicle)next_vehicle=now_ms()+(http_control?1000:vehicle_failures>=3?15000:code==200&&(sample.state=='C'||sample.state=='D')?1000:5000);
#if CONFIG_TEE_HTTP_CONTROL_TRIAL
            LOCK();bool trial=shell_http_trial.armed;UNLOCK();
            if(trial)next_vehicle=now_ms()+1000;
#endif
        }
        if(available && limits && !evcc && (!host[0] || failures>=3) && now>=next_search) {
            if(shell_scan_start()){next_search=now+shell_search_pause(search_attempts);if(search_attempts<2)search_attempts++;}
            LOCK();if(shell_found_count==1 && strcmp(shell_found_host[0],host)){strcpy(shell_active_host,shell_found_host[0]);next_read=0;}UNLOCK();
        }
        vTaskDelay(ticks(1000));
    }
}
