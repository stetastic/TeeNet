#include "ems_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t schema_size(unsigned v){
    size_t n=0;
    switch(v){
        case 23:n=offsetof(settings_t,control_status_visible);break;
        case 24:n=offsetof(settings_t,basic_mode);break;
        case 25:n=offsetof(settings_t,opendtu_prefix);break;
        case 26:n=offsetof(settings_t,shell_rs485_interface);break;
        case 27:n=offsetof(settings_t,phase_actuator_type);break;
        case 28:n=offsetof(settings_t,phase_mqtt_output_enabled);break;
        case 29:n=offsetof(settings_t,phase_mqtt_true_three_phase);break;
        case 30:n=offsetof(settings_t,phase_output_transport);break;
        case 31:n=offsetof(settings_t,phase_feedback_count);break;
        case 32:n=offsetof(settings_t,phase_feedback_pin);break;
        case 33:n=offsetof(settings_t,heatpump_enabled);break;
        case 34:n=offsetof(settings_t,phase_feedback_source);break;
        case 35:n=offsetof(settings_t,sungrow_enabled);break;
        case 36:n=offsetof(settings_t,phase_contactor_reconfigure);break;
        case 37:n=offsetof(settings_t,shell_http_control_enabled);break;
        case 38:n=offsetof(settings_t,grid_backup_enabled);break;
        case 39:n=offsetof(settings_t,shell_native_fallback);break;
        case 40:n=offsetof(settings_t,plug_autostart_enabled);break;
        case 41:n=sizeof(settings_t);break;
        default:assert(0);
    }
    return (n+3)&~(size_t)3;
}
int main(void){
    unsigned cases=0;
    for(unsigned version=23;version<=EMS_SETTINGS_VERSION;version++)
    for(unsigned low=0;low<2;low++)for(unsigned closed_single=0;closed_single<2;closed_single++){
        settings_t stored,decoded;settings_defaults(&stored);
        stored.version=version;stored.basic_mode=false;stored.grid_backup_enabled=true;
        stored.shell_native_fallback=true;
        stored.plug_autostart_enabled=low;stored.plug_autostart_mode=MODE_PV;
        stored.shell_limits_auto=true;stored.zero_feed_enabled=true;
        stored.relay_board_enabled=true;stored.phase_switch_enabled=true;stored.relay1_mode=3;
        stored.relay_active_low=low;stored.phase_feedback_closed_is_single=closed_single;
        strcpy(stored.wifi_ssid,"Existing network");strcpy(stored.wifi_password,"Existing secret");
        strcpy(stored.mqtt_uri,"mqtt://192.0.2.10:1883");
        assert(settings_decode(&stored,schema_size(version),&decoded));
        assert(decoded.grid_backup_enabled==(version>=39));
        assert(decoded.shell_native_fallback==(version>=40));
        assert(decoded.plug_autostart_enabled==(version<41||low));
        assert(decoded.plug_autostart_mode==(version>=41?MODE_PV:MODE_MANUAL));
        if(decoded.relay_active_low!=(bool)low){fprintf(stderr,"schema %u changed relay polarity\n",version);assert(0);}
        assert(!decoded.phase_feedback_closed_is_single);
        assert(!strcmp(decoded.wifi_ssid,stored.wifi_ssid)&&!strcmp(decoded.wifi_password,stored.wifi_password));
        assert(!strcmp(decoded.mqtt_uri,stored.mqtt_uri));
        assert(decoded.phase_switch_enabled&&!decoded.phase_feedback_enabled&&!decoded.enabled);
        assert(decoded.relay1_pin==12&&decoded.phase_feedback_pin==-1);
        cases++;
    }
    printf("PASS: %u old schemas retain relay polarity and credentials, retire contact inputs and keep charging stopped\n",cases);
}
