static void prepare_manual_setpoint(settings_t *next,control_mode_t previous,float previous_target,
                                    bool manual_requested,bool phases_given,bool current_given) {
    if(manual_requested && !phases_given)next->manual_phases=next->phase_switch_enabled?next->charge_phases:next->fixed_charge_phases;
    if(manual_requested && previous==MODE_PV && previous_target>0 && !current_given)next->manual_current_a=previous_target;
    if(next->mode==MODE_MANUAL && next->enabled && next->manual_current_a>=next->min_charge_a)
        next->manual_current_a=fminf(next->max_charge_a,fmaxf(next->manual_current_a,manual_minimum_current_a(next,next->manual_phases)));
}

static bool dashboard_mode_allowed_locked(control_mode_t mode) {
    return terms_accepted && !settings.external_mode_input_enabled && !evcc_control.configured && !evcc_configuring &&
        !charge_plan.active && !vehicle_plan.active && !backup_in_progress && !ota_in_progress && !restarting &&
        !phase_test_active && !phase_config_saving && !phase_mqtt_saving && !restart_pending() &&
        (!settings.enabled || settings.mode==MODE_MANUAL || settings.mode==MODE_PV) &&
        (mode==MODE_MANUAL || (!settings.basic_mode && settings.zero_feed_enabled));
}

/* Explicit dashboard choice only. A stop or plan takeover during the flash
   write must win; never copy an old enabled state back into the controller. */
static esp_err_t select_dashboard_mode(cJSON *o) {
    /* Protected by maintenance_flash_lock. NVS may already have written the
       new blob when cleanup fails. Retry even a selection matching RAM. */
    static bool storage_uncertain;
    const cJSON *item=cJSON_GetObjectItemCaseSensitive(o,"preferred_mode");
    control_mode_t mode;
    if(!cJSON_IsObject(o) || cJSON_GetArraySize(o)!=1 || !cJSON_IsString(item) ||
       !parse_mode(item->valuestring,&mode) || (mode!=MODE_MANUAL && mode!=MODE_PV))return ESP_ERR_INVALID_ARG;
    if(xSemaphoreTake(maintenance_flash_lock,ticks(2000))!=pdTRUE)return ESP_ERR_TIMEOUT;
    LOCK();
    if(!dashboard_mode_allowed_locked(mode)){
        UNLOCK();xSemaphoreGive(maintenance_flash_lock);return ESP_ERR_INVALID_STATE;
    }
    settings_t next=saved_settings;
    bool changed=next.plug_autostart_mode!=mode;
    next.plug_autostart_mode=mode;
    UNLOCK();
    esp_err_t result=(changed||storage_uncertain)?save_config(&next):ESP_OK;
    if(result==ESP_OK){
        storage_uncertain=false;
        LOCK();
        settings.plug_autostart_mode=saved_settings.plug_autostart_mode=mode;
        if(settings.enabled && settings.mode!=mode && dashboard_mode_allowed_locked(mode)){
            int64_t now=now_ms();float previous_target=target_locked(now);control_mode_t previous=settings.mode;
            settings.mode=mode;
            prepare_manual_setpoint(&settings,previous,previous_target,mode==MODE_MANUAL,false,false);
            if(phase_idle_inhibit){
                phase_idle_inhibit=false;phase_idle_unplugged_at=0;phase_hold_until=0;
            }
            memset(&wallbox_meter_hold,0,sizeof(wallbox_meter_hold));
            mode_transition_locked(previous,previous_target,now);
            event_locked("control_changed");
        }
        UNLOCK();
    }else if(result==ESP_ERR_NVS_REMOVE_FAILED || storage_uncertain){
        storage_uncertain=true;
        result=ESP_ERR_NVS_REMOVE_FAILED;
    }
    xSemaphoreGive(maintenance_flash_lock);
    return result;
}

static bool apply_control(cJSON *o,bool *mode_conflict) {
    if(!terms_accepted)return false;

    if(!cJSON_IsObject(o) || !o->child) return false;

    int64_t command_epoch,command_midnight;uint32_t command_date=calendar(&command_epoch,&command_midnight);
    LOCK();
    if(evcc_configuring || phase_mqtt_saving){UNLOCK();return false;}
#if CONFIG_TEE_HTTP_CONTROL_TRIAL
    /* Test clients must not overwrite a user command arriving between their
       last observation and this mutation. Check the revision under the same
       lock as the control update. Unconditional Stop remains available. */
    const cJSON *expected_sequence=cJSON_GetObjectItemCaseSensitive(o,"expected_event_sequence");
    if(expected_sequence&&(!cJSON_IsNumber(expected_sequence)||!isfinite(expected_sequence->valuedouble)||
       expected_sequence->valuedouble<0||expected_sequence->valuedouble>UINT32_MAX||
       expected_sequence->valuedouble!=(double)event_log.sequence)){UNLOCK();return false;}
    for(const cJSON *item=expected_sequence?expected_sequence->next:NULL;item;item=item->next)
        if(!strcmp(item->string,"expected_event_sequence")){UNLOCK();return false;}
#endif
    if(evcc_control.configured) {
        char *body=cJSON_PrintUnformatted(o);
        bool stop=evcc_emergency_stop_json(body);free(body);
        if(!stop){UNLOCK();return false;}
        evcc_local_stop(&evcc_control);
    }
    settings_t next=settings; bool valid=true,pv=false,next_battery_use=battery_use,next_battery_start_use=battery_start_use,restart=false;
    bool manual_phases_explicit=false,manual_mode_requested=false,persist_preferences=false;
    int64_t change_at=now_ms();float previous_target=target_locked(change_at);control_mode_t previous_mode=settings.mode;
    bool transition=false;
    bool user_override=cJSON_GetObjectItem(o,"mode")||cJSON_GetObjectItem(o,"enabled")||cJSON_GetObjectItem(o,"current_a");

    const cJSON *expected_mode=cJSON_GetObjectItemCaseSensitive(o,"expected_preferred_mode");
    for(cJSON *i=o->child;i;i=i->next) {

#if CONFIG_TEE_HTTP_CONTROL_TRIAL
        if(!strcmp(i->string,"expected_event_sequence"))continue;
#endif
        if(!strcmp(i->string,"expected_preferred_mode"))
            valid=i==expected_mode && cJSON_IsString(i) && cJSON_GetArraySize(o)>1 &&
                (!strcmp(i->valuestring,"manual") || !strcmp(i->valuestring,"pv"));
        else if(!strcmp(i->string,"mode")) { valid=cJSON_IsString(i) && parse_mode(i->valuestring,&next.mode); if(valid && next.mode==MODE_MANUAL) manual_mode_requested=true; }
        else if(!strcmp(i->string,"manual_phases")) { valid=cJSON_IsNumber(i) && (i->valuedouble==1 || i->valuedouble==3) && (i->valueint==(settings.fixed_charge_phases) || settings.phase_switch_enabled); if(valid){next.manual_phases=i->valueint;manual_phases_explicit=true;} }

        else if(!strcmp(i->string,"restart")) { valid=cJSON_IsBool(i); restart=cJSON_IsTrue(i); }
        else if(!strcmp(i->string,"battery_use")) { valid=cJSON_IsBool(i); next_battery_use=cJSON_IsTrue(i); }
        else if(!strcmp(i->string,"battery_start_use")) { valid=cJSON_IsBool(i); next_battery_start_use=cJSON_IsTrue(i); }
        else if(!strcmp(i->string,"enabled")) { valid=cJSON_IsBool(i); next.enabled=cJSON_IsTrue(i); }

        else if(!strcmp(i->string,"current_a") || !strcmp(i->string,"pv_surplus_a")) {

            valid=cJSON_IsNumber(i) && isfinite(i->valuedouble) && i->valuedouble>=0 && i->valuedouble<=next.max_charge_a;

            if(valid && !strcmp(i->string,"current_a")) next.manual_current_a=i->valuedouble;

            else if(valid) { next.pv_surplus_a=i->valuedouble; pv=true; }

        } else valid=false;

        if(!valid) break;

    }

    prepare_manual_setpoint(&next,previous_mode,previous_target,manual_mode_requested,manual_phases_explicit,cJSON_HasObjectItem(o,"current_a"));
    if(!next.phase_switch_enabled && next.manual_phases!=next.fixed_charge_phases)valid=false;
    if(settings.basic_mode && (next.mode==MODE_PV || next.mode==MODE_GRID_LIMIT || pv || next_battery_use || next_battery_start_use))valid=false;
    if((next_battery_use || next_battery_start_use) && (!settings.battery_protect || !settings.zero_feed_enabled)) valid=false;
    if(next.mode==MODE_OFF) next.enabled=false;
    if(valid && expected_mode && next.enabled){
        control_mode_t active_mode=settings.enabled?settings.mode:settings.plug_autostart_mode;
        if(settings.external_mode_input_enabled)active_mode=mode_contact.stable?MODE_PV:MODE_MANUAL;
        if(settings.basic_mode || !settings.zero_feed_enabled)active_mode=MODE_MANUAL;
        if(strcmp(expected_mode->valuestring,mode_name(settings.plug_autostart_mode)) ||
           next.mode!=active_mode || charge_plan.active || vehicle_plan.active ||
           (settings.external_mode_input_enabled && !contact_gpio_ready)){
            if(mode_conflict)*mode_conflict=true;
            UNLOCK();return false;
        }
    }
    if(restart && phase_state==PHASE_FAULT && !phase_can_unlock_locked(now_ms())) valid=false;

    if(valid && (!pv || !settings.zero_feed_enabled) && !restarting && !ota_in_progress && ((!phase_test_active&&!phase_config_saving) || !next.enabled) && (!restart_pending() || !next.enabled)) {

        /* Restore before changing preferences or starting a controller. A
           later persistence pass must not overwrite newly started timers. */
        restore_control_memory_locked(change_at,command_date?command_epoch:0,true);
        /* Discard an in-flight plug observation that predates an explicit stop. */
        if(settings.plug_autostart_enabled && !next.enabled &&
           (cJSON_GetObjectItem(o,"enabled") || cJSON_GetObjectItem(o,"mode")))evcc_poll_generation++;
        if(user_override && (!settings.enabled || !next.enabled))plug_autostart_running=false;

        transition=next.mode!=settings.mode || next.enabled!=settings.enabled;
        if(transition||next.manual_phases!=settings.manual_phases)memset(&wallbox_meter_hold,0,sizeof(wallbox_meter_hold));
        if(phase_test_active&&user_override&&!next.enabled)phase_test_end_locked();

        if((restart && charge_guard.latched) || (next.enabled && !settings.enabled)) memset(&charge_guard,0,sizeof(charge_guard));
        if(restart && phase_can_unlock_locked(now_ms())) {
            phase_goal=phase_shelly_remote()?phase_observed():3;
            if(phase_shelly_remote()){phase_shelly_uncertain=false;phase_shelly_pending=false;}
            if(phase_mqtt_remote()){
                phase_mqtt_pending=false;phase_mqtt_known=false;phase_goal=3;
                phase_stop_at=now_ms();phase_zero_at=0;phase_state=PHASE_STOPPING;
            }else {settings.charge_phases=phase_goal;phase_move_at=now_ms();phase_state=PHASE_SETTLING;}
        }
        if(phase_idle_inhibit && next.enabled &&
           (restart || !settings.enabled || next.mode!=settings.mode ||
            next.manual_phases!=settings.manual_phases ||
            fabsf(next.manual_current_a-settings.manual_current_a)>=0.05f)) {
            phase_idle_inhibit=false; phase_idle_unplugged_at=0; phase_hold_until=0;
        }
        if(!next.enabled)phase_idle_unplugged_at=0;

        if(next_battery_use!=battery_use || next_battery_start_use!=battery_start_use) {
            persist_preferences=true;
            battery_use=next_battery_use;
            battery_start_use=next_battery_start_use;
            if(!battery_use) {battery_buffer.started=false;battery_buffer.active=false;battery_buffer.remaining_ms=0;}
            if(settings.zero_feed_enabled && fresh(now_ms(),house_power_at,house_meter_ttl()) && fresh(now_ms(),actual_at,wallbox_meter_ttl())) {
                int64_t now=now_ms();
                settings.pv_surplus_a=pv_available_current_locked(now,house_power_w);
                pv_at=now_ms(); next.pv_surplus_a=settings.pv_surplus_a;
                /* Recalculate availability immediately, but let the regular
                   PV controller ramp down and apply its 30-second deficit
                   grace period. A preference toggle is not an emergency stop.
                   SOC limits and stale telemetry still block independently. */
            }
        }

        if(next.enabled!=settings.enabled){memset(&http_regulator,0,sizeof(http_regulator));memset(&manual_filter,0,sizeof(manual_filter));}
        settings.mode=next.mode; settings.enabled=next.enabled;
        if(!next.enabled)wired_backup_armed=false;

        settings.manual_current_a=next.manual_current_a; settings.manual_phases=next.manual_phases; settings.pv_surplus_a=next.pv_surplus_a;
        if(transition)mode_transition_locked(previous_mode,previous_target,change_at);
        if(user_override && charge_plan.active){charge_plan.active=false;plan_phase=PLAN_OFF;plan_dirty=true;plan_revision++;event_locked("plan_cancelled");}
        if(user_override)event_locked(next.enabled?"control_changed":"user_stop");

        if(pv) pv_at=now_ms();

    }

    else valid=false;

    UNLOCK();
    if(valid && persist_preferences) {
        if(xSemaphoreTake(maintenance_flash_lock,ticks(2000))==pdTRUE){valid=save_control_memory(true);xSemaphoreGive(maintenance_flash_lock);}
        else valid=false;
    }
    return valid;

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
