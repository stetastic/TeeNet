#include <stdio.h>
#include "ems_core.h"
#include "hardware_profile.h"
#include "shelly_phase.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <ctype.h>

void settings_defaults(settings_t *s) {
    memset(s, 0, sizeof(*s));
    s->version = EMS_SETTINGS_VERSION;
    s->vehicle_manual_soc_prompt=true;
    s->wallbox_shelly_reverse=true;
    s->huawei_unit_id=1;
    s->sungrow_unit_id=1;s->sungrow_port=502;strcpy(s->sungrow_model,"SH10RT");
    strcpy(s->mqtt_prefix, "wallbox-ems");
    strcpy(s->heatpump_source,"shelly_gen2");
    strcpy(s->heatpump_input_topic,"wallbox-ems/input/heatpump_power_w");
    strcpy(s->heatpump_output_topic,"wallbox-ems/sensor/heatpump_power_w");
    s->heatpump_publish_enabled=true;
    s->wallbox_tx_pin=EMS_DEFAULT_SHELL_TX_PIN; s->wallbox_rx_pin=EMS_DEFAULT_SHELL_RX_PIN; s->wallbox_rts_pin=-1;
    s->xemex_tx_pin=EMS_DEFAULT_METER_TX_PIN; s->xemex_rx_pin=EMS_DEFAULT_METER_RX_PIN; s->xemex_rts_pin=-1;
    s->wallbox_address=s->xemex_address=1;
    s->grid_limit_a=32; s->max_charge_a=16; s->min_charge_a=EMS_DEFAULT_MIN_CHARGE_A;
    s->manual_current_a=EMS_DEFAULT_MIN_CHARGE_A; s->nominal_v=230; s->power_factor=1; s->price_kwh=0.25f; s->solar_price_kwh=0.08f;
    strcpy(s->house_meter_type,"tasmota"); strcpy(s->house_meter_host,"192.168.1.77"); s->zero_reserve_w=0;
    s->battery_reserve_soc=50;
    s->current_offset_a=0.8f;
    s->xemex_coils=1;
    strcpy(s->wallbox_meter_type,"xemex"); s->meter_baud=9600; s->meter_format=1;
    s->charge_phases=3; s->manual_phases=3; s->fixed_charge_phases=3;
    s->phase_feedback_enabled=false;
    s->phase_feedback_source=2;
    s->phase_feedback_count=1;
#if defined(CONFIG_TEE_BOARD_ATOMS3_LITE) && CONFIG_TEE_BOARD_ATOMS3_LITE
    strcpy(s->wallbox_meter_type,"shelly_gen2");s->shell_rs485_interface=2;s->phase_actuator_type=1;
    s->wallbox_tx_pin=2;s->wallbox_rx_pin=1;
#endif
    s->phase_feedback_closed_is_single=false;
    s->control_status_visible=true;
    s->basic_mode=true;
    s->grid_backup_enabled=true;
    s->shell_native_fallback=true;
    s->plug_autostart_enabled=true;
    s->plug_autostart_mode=MODE_MANUAL;
    s->mqtt_enabled=true;
    s->relay1_pin=EMS_DEFAULT_RELAY_PIN; s->relay2_pin=14;
    s->phase_feedback_pin=-1;
    s->phase_feedback_second_pin=-1;
    s->status_led_pin=EMS_DEFAULT_LED_PIN;
    s->battery_cloud_limit_w=4000; s->battery_assist_limit_w=4000;
    s->pv_house_priority_w=4000; s->pv_car_priority_w=6000;
    strcpy(s->opendtu_prefix,"opendtu");

    s->external_mode_input_pin=EMS_DEFAULT_MODE_INPUT_PIN; s->evu_input_pin=EMS_DEFAULT_EVU_INPUT_PIN; s->evu_limit_a=0;
    s->house_tx_pin=EMS_DEFAULT_HOUSE_TX_PIN; s->house_rx_pin=EMS_DEFAULT_HOUSE_RX_PIN; s->house_rts_pin=-1;
    s->house_address=1; s->house_meter_baud=9600; s->house_meter_format=0; s->house_xemex_coils=3;
    s->ads_sda_pin=8; s->ads_scl_pin=9; s->ads_wallbox_address=0x48; s->ads_house_address=0x49;
    s->ads_coil_rating_a=50; s->ads_full_scale_v=0.333f;
}
static bool range(double n, double lo, double hi) { return isfinite(n) && n>=lo && n<=hi; }
void settings_basic_mode(settings_t *s) {
    if(!s->mqtt_enabled)s->mqtt_input_source=0;
    if(!s->battery_protect || !s->zero_feed_enabled)s->pv_allocation_enabled=false;
    if(!s->basic_mode)return;
    s->expert_mode=false; s->pv_allocation_enabled=false;
    s->evcc_feature_enabled=false;
    s->zero_feed_enabled=s->battery_protect=s->vehicle_soc_enabled=s->pv_display_enabled=false;
    s->charge_plan_enabled=s->external_mode_input_enabled=s->evu_input_enabled=s->grid_guard_enabled=false;
    s->phase_switch_enabled=s->relay_board_enabled=false;
    s->huawei_enabled=s->huawei_battery=s->huawei_pv=false;
    s->sungrow_enabled=s->sungrow_battery=s->sungrow_pv=false;
    s->heatpump_enabled=false;
    s->mqtt_input_source=0;
    /* An inactive Huawei/serial house meter must not reserve pins or require a host. */
    strcpy(s->house_meter_type,"tasmota");
    if(s->mode!=MODE_OFF && s->mode!=MODE_MANUAL){s->mode=MODE_OFF;s->enabled=false;}
}
void settings_fixed_pins(settings_t *s) {
    /* Retired fields remain normalized; expert pin assignments are preserved. */
    s->relay2_pin=14;
    s->relay2_mode=0;s->nominal_v=230;
    /* New boards default to active High. Preserve commissioned active-Low
       hardware when loading or restoring an existing installation. */
    /* Old contact fields occupy reserved NVS bytes only. They never reserve pins. */
    if(s->phase_feedback_source==0)s->phase_feedback_source=2;
    s->phase_feedback_enabled=phase_uses_voltage(s);
    s->phase_feedback_count=1;s->phase_feedback_closed_is_single=false;
    s->phase_feedback_pin=s->phase_feedback_second_pin=-1;
    s->phase_no_feedback_acknowledged=true;s->phase_shelly_pulse=false;
    s->wallbox_rts_pin=s->xemex_rts_pin=s->house_rts_pin=-1;
    /* Tail485 plugs into the AtomS3 Lite's fixed Grove port: TX G2, RX G1. */
    if(s->shell_rs485_interface==2){s->wallbox_tx_pin=2;s->wallbox_rx_pin=1;}
    if(s->meter_rs485_interface==2){s->xemex_tx_pin=2;s->xemex_rx_pin=1;}
    if(s->house_rs485_interface==2){s->house_tx_pin=2;s->house_rx_pin=1;}
}
#include "gpio_map.inc"
static bool pin_valid(int pin) { return !settings_gpio_reason(pin,false)[0]; }
bool settings_shell_pin_available(const settings_t *s,int pin,bool tx) {
    if(s->shell_rs485_interface==1)return true; /* UART pins are unused. */
    bool wallbox_serial=s->meter_rs485_interface!=1 && strcmp(s->wallbox_meter_type,"shelly_gen2") && strcmp(s->wallbox_meter_type,"shelly_em1") && strcmp(s->wallbox_meter_type,"em24_tcp");
    if(!pin_valid(pin) || pin==(tx?s->wallbox_rx_pin:s->wallbox_tx_pin) ||
       (wallbox_serial && (pin==s->xemex_tx_pin || pin==s->xemex_rx_pin))) return false;
    bool serial=s->house_rs485_interface!=1 && (!strcmp(s->house_meter_type,"xemex") || sdm_profile(s->house_meter_type)!=NULL);
    return !(serial && (pin==s->house_tx_pin || pin==s->house_rx_pin)) &&
        !(s->external_mode_input_enabled && pin==s->external_mode_input_pin) &&
        !(s->evu_input_enabled && pin==s->evu_input_pin) &&
        !(s->relay_board_enabled && s->phase_actuator_type==0 && pin==s->relay1_pin) &&
        pin!=s->status_led_pin;
}
static bool rs485_endpoint_parts(const char *text,size_t capacity,uint32_t *address,unsigned *port) {
    if(!text || !memchr(text,0,capacity) || !text[0])return false;
    const char *p=text;uint32_t ip=0;
    for(unsigned octet=0;octet<4;octet++){
        unsigned value=0,digits=0;
        while(*p>='0' && *p<='9'){value=value*10+(unsigned)(*p++-'0');if(++digits>3||value>255)return false;}
        if(!digits)return false;
        ip=(ip<<8)|value;
        if(octet<3){if(*p++!='.')return false;}
    }
    unsigned selected=8899;
    if(*p==':'){
        p++;selected=0;if(!*p)return false;
        while(*p>='0' && *p<='9'){selected=selected*10+(unsigned)(*p++-'0');if(selected>65535)return false;}
        if(!selected)return false;
    }
    if(*p || !ip || ip==UINT32_MAX || (ip>>24)>=224)return false;
    *address=ip;*port=selected;return true;
}
bool rs485_endpoint_valid(const char *text,size_t capacity) {
    uint32_t address;unsigned port;return rs485_endpoint_parts(text,capacity,&address,&port);
}
static bool rs485_same_endpoint(const char *a,const char *b) {
    uint32_t x,y;unsigned p,q;
    return rs485_endpoint_parts(a,64,&x,&p) && rs485_endpoint_parts(b,64,&y,&q) && x==y && p==q;
}
static bool mqtt_topic_valid(const char *text,size_t size,bool required) {
    if(!memchr(text,0,size) || (required&&!text[0]))return false;
    for(const unsigned char *p=(const unsigned char *)text;*p;p++)if(*p<32||*p==127||*p=='#'||*p=='+')return false;
    return true;
}
bool phase_three_phase_meter(const settings_t *s) {
    if(!memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)))return false;
    return !strcmp(s->wallbox_meter_type,"sdm630")||!strcmp(s->wallbox_meter_type,"sdm630mct")||
        !strcmp(s->wallbox_meter_type,"em24_tcp")||!strcmp(s->wallbox_meter_type,"shelly_gen2")||
        (!strcmp(s->wallbox_meter_type,"xemex")&&s->xemex_coils==3);
}
unsigned phase_measured_currents(const settings_t *s){
    if(!memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)))return 0;
    if(!strcmp(s->wallbox_meter_type,"xemex"))return s->xemex_coils>=1&&s->xemex_coils<=3?s->xemex_coils:0;
    return phase_three_phase_meter(s)?3:1;
}
bool phase_switch_meter_supported(const settings_t *s){return phase_measured_currents(s)>=2;}
bool phase_uses_voltage(const settings_t *s){return s->phase_feedback_source==1;}
bool settings_tail485_valid(const settings_t *s){
    unsigned n=(s->shell_rs485_interface==2)+(s->meter_rs485_interface==2)+(s->house_rs485_interface==2);
    if(!n)return true;
#if !defined(CONFIG_TEE_BOARD_ATOMS3_LITE) || !CONFIG_TEE_BOARD_ATOMS3_LITE
    return false;
#else
    return n==1 && (s->shell_rs485_interface!=2||(s->wallbox_tx_pin==2&&s->wallbox_rx_pin==1)) &&
        (s->meter_rs485_interface!=2||(s->xemex_tx_pin==2&&s->xemex_rx_pin==1)) &&
        (s->house_rs485_interface!=2||(s->house_tx_pin==2&&s->house_rx_pin==1));
#endif
}
bool phase_measured_zero(const settings_t *s,const float actual[3],float limit){
    unsigned count=phase_measured_currents(s);if(count<2||count>3||!isfinite(limit)||limit<=0)return false;
    for(unsigned p=0;p<count;p++)if(!isfinite(actual[p])||actual[p]<0||actual[p]>=limit)return false;
    return true;
}
/* Current cannot prove that an idle phase has voltage. It can only disprove
   an expected single-phase state when a measured switched phase draws current. */
bool phase_current_mismatch(const settings_t *s,const float actual[3]){
    if(!s->phase_switch_enabled||s->charge_phases!=1||!actual)return false;
    unsigned count=phase_measured_currents(s);
    for(unsigned p=1;p<count&&p<3;p++)if(isfinite(actual[p])&&actual[p]>=1)return true;
    return false;
}
bool phase_mqtt_output_value(const settings_t *s,unsigned phases) {
    return s->phase_mqtt_true_three_phase?phases==3:phases==1;
}
bool phase_output_settings_supported(const settings_t *s) {
    if(!phase_switch_meter_supported(s)||s->phase_output_transport>3)return false;
    if(s->phase_output_transport==0){char topic[128];return s->mqtt_enabled&&phase_mqtt_output_topic(s,topic,sizeof(topic));}
    return shelly_phase_endpoint_valid(s->phase_output_host,sizeof(s->phase_output_host))&&
        (s->phase_output_transport!=3||s->phase_output_password[0])&&
        (s->phase_output_switch_id==0||s->phase_output_switch_id==100);
}
bool phase_mqtt_output_topic(const settings_t *s,char *out,size_t capacity) {
    if(!mqtt_topic_valid(s->phase_mqtt_topic,sizeof(s->phase_mqtt_topic),false)||
       !mqtt_topic_valid(s->mqtt_prefix,sizeof(s->mqtt_prefix),true))return false;
    int length=s->phase_mqtt_topic[0]?snprintf(out,capacity,"%s",s->phase_mqtt_topic):
        snprintf(out,capacity,"%s/output/single_phase",s->mqtt_prefix);
    if(length<=0||(size_t)length>=capacity||out[0]=='$')return false;
    size_t prefix=strlen(s->mqtt_prefix);
    if(!strncmp(out,s->mqtt_prefix,prefix)&&out[prefix]=='/') {
        const char *tail=out+prefix+1;
        if(!strncmp(tail,"command/",8)||!strncmp(tail,"input/",6)||!strncmp(tail,"sensor/",7)||
           !strcmp(tail,"state")||!strcmp(tail,"availability"))return false;
    }
    return true;
}
bool heatpump_settings_valid(const settings_t *s) {
    if(!s || !memchr(s->mqtt_prefix,0,sizeof(s->mqtt_prefix)) ||
       !memchr(s->mqtt_uri,0,sizeof(s->mqtt_uri)) ||
       !memchr(s->phase_mqtt_topic,0,sizeof(s->phase_mqtt_topic)) ||
       !memchr(s->heatpump_source,0,sizeof(s->heatpump_source)) ||
       !memchr(s->heatpump_host,0,sizeof(s->heatpump_host)) ||
       !memchr(s->heatpump_input_topic,0,sizeof(s->heatpump_input_topic)) ||
       !memchr(s->heatpump_output_topic,0,sizeof(s->heatpump_output_topic)))return false;
    bool mqtt=!strcmp(s->heatpump_source,"mqtt");
    if(!mqtt && strcmp(s->heatpump_source,"shelly_gen2") && strcmp(s->heatpump_source,"shelly_em1"))return false;
    if(!s->heatpump_enabled)return true;
    if(mqtt&&(!mqtt_topic_valid(s->heatpump_input_topic,sizeof(s->heatpump_input_topic),true)||s->heatpump_input_topic[0]=='$'))return false;
    if(s->heatpump_publish_enabled&&(!mqtt_topic_valid(s->heatpump_output_topic,sizeof(s->heatpump_output_topic),true)||s->heatpump_output_topic[0]=='$'))return false;
    if(s->basic_mode)return false;
    if(mqtt && (!s->mqtt_enabled || !s->mqtt_uri[0] || !s->heatpump_input_topic[0]))return false;
    if(mqtt && !strncmp(s->heatpump_input_topic,s->mqtt_prefix,strlen(s->mqtt_prefix)) &&
       s->heatpump_input_topic[strlen(s->mqtt_prefix)]=='/') {
        const char *tail=s->heatpump_input_topic+strlen(s->mqtt_prefix)+1;
        if(!strncmp(tail,"command/",8)||!strncmp(tail,"output/",7)||
           !strcmp(tail,"state")||!strcmp(tail,"availability"))return false;
    }
    if(!mqtt && !shelly_phase_endpoint_valid(s->heatpump_host,sizeof(s->heatpump_host)))return false;
    if(s->heatpump_publish_enabled && (!s->heatpump_output_topic[0] ||
       (mqtt&&!strcmp(s->heatpump_input_topic,s->heatpump_output_topic))))return false;
    if(s->heatpump_publish_enabled&&s->phase_mqtt_topic[0]&&
       !strcmp(s->heatpump_output_topic,s->phase_mqtt_topic))return false;
    size_t prefix=strlen(s->mqtt_prefix);
    if(s->heatpump_publish_enabled && !strncmp(s->heatpump_output_topic,s->mqtt_prefix,prefix) &&
       s->heatpump_output_topic[prefix]=='/') {
        const char *tail=s->heatpump_output_topic+prefix+1;
        if(!strncmp(tail,"command/",8)||!strncmp(tail,"input/",6)||!strncmp(tail,"output/",7)||
           !strcmp(tail,"state")||!strcmp(tail,"availability")||!strcmp(tail,"sensor/wallbox_power_w"))return false;
    }
    return true;
}
bool heatpump_parse_value(const char *payload,float *watts,bool *available) {
    if(!payload||!watts||!available)return false;
    *available=false;
    if(!strcmp(payload,"unavailable")||!strcmp(payload,"unknown")||!strcmp(payload,"null"))return true;
    double value;
    if(!parse_number(payload,0,50000,&value))return false;
    *watts=(float)value;*available=true;return true;
}
bool settings_valid(const settings_t *s) {
    if(!heatpump_settings_valid(s))return false;
#if defined(CONFIG_TEE_BOARD_ATOMS3_LITE) && CONFIG_TEE_BOARD_ATOMS3_LITE
    if(!strcmp(s->wallbox_meter_type,"xemex"))return false;
#endif
    if(!settings_tail485_valid(s)||s->phase_feedback_source<1||s->phase_feedback_source>2||s->phase_voltage_protocol>2||
       !memchr(s->phase_voltage_host,0,sizeof(s->phase_voltage_host)))return false;
    if(s->phase_switch_enabled){
        if(phase_uses_voltage(s)&&(!shelly_phase_endpoint_valid(s->phase_voltage_host,sizeof(s->phase_voltage_host))||!s->phase_feedback_enabled))return false;

    }
    if(s->phase_shelly_pulse||s->phase_actuator_type>3 ||
       s->phase_shelly_model>12 || !memchr(s->phase_output_password,0,sizeof(s->phase_output_password)) ||
       !memchr(s->phase_shelly_host,0,sizeof(s->phase_shelly_host)) ||
       !memchr(s->phase_shelly_password,0,sizeof(s->phase_shelly_password)) ||
       !memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)))return false;
    if(!memchr(s->phase_mqtt_topic,0,sizeof(s->phase_mqtt_topic)))return false;
    if(s->phase_output_transport>3||!memchr(s->phase_output_host,0,sizeof(s->phase_output_host))||
       (s->phase_output_switch_id!=0&&s->phase_output_switch_id!=100))return false;
    if(s->phase_output_host[0]&&!shelly_phase_endpoint_valid(s->phase_output_host,sizeof(s->phase_output_host)))return false;
    if(s->phase_actuator_type==2&&s->phase_switch_enabled&&
       ((s->phase_feedback_enabled&&!phase_uses_voltage(s))||!phase_output_settings_supported(s)))return false;
    if(s->phase_shelly_host[0]&&!shelly_phase_endpoint_valid(s->phase_shelly_host,sizeof(s->phase_shelly_host)))return false;
    if((s->phase_actuator_type==1||s->phase_actuator_type==3) && s->phase_switch_enabled &&
       (!s->phase_shelly_host[0] ||
        (s->phase_actuator_type==3&&s->phase_shelly_model!=4&&s->phase_shelly_model!=12) ||
        !phase_switch_meter_supported(s)))return false;
    if(s->shell_rs485_interface>2 || s->meter_rs485_interface>2 || s->house_rs485_interface>2 ||
       !memchr(s->shell_rs485_host,0,sizeof(s->shell_rs485_host)) ||
       !memchr(s->meter_rs485_host,0,sizeof(s->meter_rs485_host)) ||
       !memchr(s->house_rs485_host,0,sizeof(s->house_rs485_host)) ||
       !memchr(s->house_meter_type,0,sizeof(s->house_meter_type)) ||
       !memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)))return false;
    bool serial_meter=strcmp(s->wallbox_meter_type,"shelly_gen2") && strcmp(s->wallbox_meter_type,"shelly_em1") && strcmp(s->wallbox_meter_type,"em24_tcp");
    bool serial_house=!strcmp(s->house_meter_type,"xemex") || sdm_profile(s->house_meter_type)!=NULL;
    if((s->shell_rs485_interface==1 && !rs485_endpoint_valid(s->shell_rs485_host,sizeof(s->shell_rs485_host))) ||
       (serial_meter && s->meter_rs485_interface==1 && !rs485_endpoint_valid(s->meter_rs485_host,sizeof(s->meter_rs485_host))) ||
       (serial_house && s->house_rs485_interface==1 && !rs485_endpoint_valid(s->house_rs485_host,sizeof(s->house_rs485_host))))return false;
    if((s->shell_rs485_interface==1 && serial_meter && s->meter_rs485_interface==1 && rs485_same_endpoint(s->shell_rs485_host,s->meter_rs485_host)) ||
       (s->shell_rs485_interface==1 && serial_house && s->house_rs485_interface==1 && rs485_same_endpoint(s->shell_rs485_host,s->house_rs485_host)) ||
       (serial_meter && s->meter_rs485_interface==1 && serial_house && s->house_rs485_interface==1 && rs485_same_endpoint(s->meter_rs485_host,s->house_rs485_host)))return false;
    if(!mqtt_topic_valid(s->opendtu_prefix,sizeof(s->opendtu_prefix),s->mqtt_input_source==2) ||
       !mqtt_topic_valid(s->opendtu_pv_topic,sizeof(s->opendtu_pv_topic),s->mqtt_input_source==2&&s->pv_display_enabled) ||
       !mqtt_topic_valid(s->opendtu_pv_valid_topic,sizeof(s->opendtu_pv_valid_topic),false))return false;
    if(s->mqtt_input_source==2 && (s->opendtu_prefix[strlen(s->opendtu_prefix)-1]=='/' || !strcmp(s->opendtu_prefix,s->mqtt_prefix)))return false;

    if(!memchr(s->house_meter_type,0,sizeof(s->house_meter_type)) ||
       !memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)) ||
       !memchr(s->house_meter_password,0,sizeof(s->house_meter_password)) ||
       !memchr(s->wallbox_meter_host,0,sizeof(s->wallbox_meter_host)) ||
       !memchr(s->wallbox_meter_password,0,sizeof(s->wallbox_meter_password))) return false;
    bool house_serial=s->house_rs485_interface!=1 && (!strcmp(s->house_meter_type,"xemex") || sdm_profile(s->house_meter_type)!=NULL);
    bool wallbox_serial=s->meter_rs485_interface!=1 && serial_meter;
    if(!strcmp(s->house_meter_type,"sdm230") || !strcmp(s->house_meter_type,"sdm120") ||
       (!strcmp(s->house_meter_type,"xemex") && s->house_xemex_coils!=3))return false;
    if(!settings_gpio_valid(s))return false;
    const int pins[]={s->wallbox_tx_pin,s->wallbox_rx_pin,s->wallbox_rts_pin,
        s->xemex_tx_pin,s->xemex_rx_pin,s->xemex_rts_pin,s->house_tx_pin,s->house_rx_pin,s->house_rts_pin,
        s->external_mode_input_pin,s->evu_input_pin,s->relay1_pin,s->relay2_pin};
    const bool used[]={s->shell_rs485_interface!=1,s->shell_rs485_interface!=1,s->shell_rs485_interface!=1 && s->wallbox_rts_pin!=-1,
        wallbox_serial,wallbox_serial,wallbox_serial && s->xemex_rts_pin!=-1,
        house_serial,house_serial,house_serial && s->house_rts_pin!=-1,
        s->external_mode_input_enabled,s->evu_input_enabled,
        s->relay_board_enabled && s->phase_actuator_type==0,false};
    for(unsigned i=0;i<sizeof(pins)/sizeof(pins[0]);i++) if(used[i]) {
        if(!pin_valid(pins[i])) return false;
        for(unsigned j=0;j<i;j++) if(used[j] && pins[i]==pins[j]) return false;
    }
    if(s->vehicle_fixed_profile>4)return false;
    if(s->ads1115_enabled) return false; /* retired input cannot be reactivated */
    if(s->mqtt_input_source>2 || s->relay1_mode>3 || s->relay2_mode>2 ||
       (s->phase_switch_enabled && (!s->relay_board_enabled || s->relay1_mode!=3))) return false;
    if(!s->mqtt_enabled && (s->vehicle_soc_enabled || s->homeassistant_enabled ||
       (s->pv_display_enabled && !(s->huawei_enabled && s->huawei_pv) && !(s->sungrow_enabled && s->sungrow_pv)) ||
       (s->battery_protect && !(s->huawei_enabled && s->huawei_battery) && !(s->sungrow_enabled && s->sungrow_battery))))return false;
    if(!memchr(s->huawei_host,0,sizeof(s->huawei_host)) || s->huawei_unit_id>247)return false;
    if(s->huawei_enabled && !s->huawei_host[0])return false;
    for(const unsigned char *p=(const unsigned char *)s->huawei_host;*p;p++)if(!isalnum(*p)&&*p!='.'&&*p!='-'&&*p!=':')return false;
    if(!strcmp(s->house_meter_type,"huawei") && !s->huawei_enabled)return false;
    if(!memchr(s->sungrow_host,0,sizeof(s->sungrow_host))||!memchr(s->sungrow_model,0,sizeof(s->sungrow_model))||
       s->sungrow_profile>3||s->sungrow_unit_id<1||s->sungrow_unit_id>247||s->sungrow_port<1||s->sungrow_port>65535)return false;
    for(const unsigned char *p=(const unsigned char *)s->sungrow_host;*p;p++)if(!isalnum(*p)&&*p!='.'&&*p!='-')return false;
    for(const unsigned char *p=(const unsigned char *)s->sungrow_model;*p;p++)if(!isalnum(*p)&&*p!='.'&&*p!='-'&&*p!=' ')return false;
    if(s->sungrow_enabled&&(!s->sungrow_host[0]||!s->sungrow_model[0]))return false;
    if(s->sungrow_enabled&&((s->sungrow_profile==0&&strncmp(s->sungrow_model,"SH",2))||
       ((s->sungrow_profile==1||s->sungrow_profile==2)&&strncmp(s->sungrow_model,"SG",2))||
       (s->sungrow_profile==3&&strcmp(s->sungrow_model,"iHomeManager"))))return false;
    if(s->sungrow_enabled&&s->huawei_enabled&&((s->sungrow_pv&&s->huawei_pv)||(s->sungrow_battery&&s->huawei_battery)))return false;
    if(s->sungrow_enabled&&s->sungrow_battery&&(s->sungrow_profile==1||s->sungrow_profile==2))return false;
    if(!strcmp(s->house_meter_type,"sungrow")&&(!s->sungrow_enabled||s->sungrow_profile==1))return false;

    const char *strings[]={s->wifi_ssid,s->wifi_password,s->mqtt_uri,s->mqtt_username,s->mqtt_password,s->mqtt_prefix};
    const size_t sizes[]={33,65,128,65,65,64};
    for (int i=0;i<6;i++) if (!memchr(strings[i],0,sizes[i])) return false;
    size_t pw=strlen(s->wifi_password);
    if (pw && (pw<8 || pw>63)) return false;
    if (s->mqtt_uri[0] && strncmp(s->mqtt_uri,"mqtt://",7) && strncmp(s->mqtt_uri,"mqtts://",8)) return false;
    if (s->mqtt_uri[0] && !strstr(s->mqtt_uri,"://")[3]) return false;
    /* Credentials are separate so config responses never expose URI passwords. */
    if (strchr(s->mqtt_uri,'@')) return false;
    if (!s->mqtt_prefix[0] || s->mqtt_prefix[0]=='/' || s->mqtt_prefix[strlen(s->mqtt_prefix)-1]=='/') return false;
    for (const unsigned char *p=(const unsigned char *)s->mqtt_prefix;*p;p++)
        if (!isalnum(*p) && *p!='/' && *p!='_' && *p!='-') return false;
    if(!memchr(s->house_meter_type,0,sizeof(s->house_meter_type)) || !memchr(s->house_meter_host,0,sizeof(s->house_meter_host))) return false;
    if(strcmp(s->house_meter_type,"tasmota") && strcmp(s->house_meter_type,"shelly_gen2") && strcmp(s->house_meter_type,"shelly_em1") &&
       strcmp(s->house_meter_type,"xemex") && strcmp(s->house_meter_type,"huawei") && strcmp(s->house_meter_type,"sungrow") && strcmp(s->house_meter_type,"em24_tcp") && !sdm_profile(s->house_meter_type)) return false;
    if(!memchr(s->wallbox_meter_type,0,sizeof(s->wallbox_meter_type)) || !memchr(s->house_power_path,0,sizeof(s->house_power_path))) return false;
    bool network_wallbox=!strcmp(s->wallbox_meter_type,"shelly_gen2") || !strcmp(s->wallbox_meter_type,"shelly_em1") || !strcmp(s->wallbox_meter_type,"em24_tcp");
    bool network_unconfigured=false;
#if defined(CONFIG_TEE_BOARD_ATOMS3_LITE) && CONFIG_TEE_BOARD_ATOMS3_LITE
    /* First installation has no meter address yet. Preserve a valid stopped
       configuration; commissioning and fresh-current gates still block charging. */
    network_unconfigured=!s->control_verified&&!s->enabled;
#endif
    if(strcmp(s->wallbox_meter_type,"xemex") && !sdm_profile(s->wallbox_meter_type) && !network_wallbox) return false;
    if(s->meter_baud!=1200 && s->meter_baud!=2400 && s->meter_baud!=4800 && s->meter_baud!=9600 && s->meter_baud!=19200 && s->meter_baud!=38400) return false;
    bool house_url=!strncmp(s->house_power_path,"http://",7) || !strncmp(s->house_power_path,"https://",8);
    bool network_house=!strcmp(s->house_meter_type,"tasmota") || !strcmp(s->house_meter_type,"shelly_gen2") || !strcmp(s->house_meter_type,"shelly_em1") || !strcmp(s->house_meter_type,"em24_tcp");
    if(!strcmp(s->house_meter_type,"em24_tcp") && !s->house_meter_host[0])return false;
    bool directional_house=network_house || !strcmp(s->house_meter_type,"huawei") || !strcmp(s->house_meter_type,"sungrow") || sdm_profile(s->house_meter_type)!=NULL;
    if(!memchr(s->shell_setup_host,0,sizeof(s->shell_setup_host)))return false;
    if(s->plug_autostart_mode!=MODE_MANUAL&&s->plug_autostart_mode!=MODE_PV)return false;
    if(s->plug_autostart_enabled&&s->plug_autostart_mode==MODE_PV&&(s->basic_mode||!s->zero_feed_enabled))return false;
    if(s->shell_http_control_enabled&&(!s->shell_setup_host[0]||s->max_charge_a>16))return false;
    for(const unsigned char *p=(const unsigned char *)s->shell_setup_host;*p;p++)if(!isalnum(*p)&&*p!='.'&&*p!='-')return false;
    if(s->meter_format>3 || s->house_meter_format>3 || (s->zero_feed_enabled && (!directional_house || (network_house && !s->house_meter_host[0] && !house_url)))) return false;
    for(const unsigned char *p=(const unsigned char *)s->house_meter_host;*p;p++) if(!isalnum(*p) && *p!='.' && *p!='-' && *p!=':') return false;
    for(const unsigned char *p=(const unsigned char *)s->wallbox_meter_host;*p;p++) if(!isalnum(*p) && *p!='.' && *p!='-' && *p!=':') return false;
    return s->version==EMS_SETTINGS_VERSION && s->xemex_coils>=1 && s->xemex_coils<=3 && s->wallbox_address>=1 && s->wallbox_address<=247 &&
        s->xemex_address>=1 && s->xemex_address<=247 &&
        range(s->grid_limit_a,EMS_MIN_CHARGE_A,200) && range(s->max_charge_a,EMS_MIN_CHARGE_A,63) && s->max_charge_a<=s->grid_limit_a &&
        range(s->min_charge_a,EMS_MIN_CHARGE_A,s->max_charge_a) && range(s->manual_current_a,0,s->max_charge_a) &&
        range(s->pv_surplus_a,0,s->max_charge_a) && range(s->mode,MODE_OFF,MODE_PV) &&
        range(s->nominal_v,100,260) && range(s->power_factor,0.1,1) && range(s->price_kwh,0,10) && range(s->zero_reserve_w,-5000,5000) &&
        range(s->battery_reserve_soc,0,100) && (!s->battery_protect || (s->zero_feed_enabled && s->zero_reserve_w<=0)) &&
        s->pv_priority<=2 && range(s->pv_house_priority_w,0,30000) && range(s->pv_car_priority_w,500,22000) &&
        (!s->pv_allocation_enabled || (s->battery_protect && s->zero_feed_enabled && !s->basic_mode)) &&
        range(s->battery_cloud_limit_w,500,4000) && range(s->battery_assist_limit_w,500,4000) &&
        range(s->current_offset_a,0,2) && range(s->solar_price_kwh,0,10) && s->min_charge_a-s->current_offset_a>=EMS_MIN_CHARGE_A &&
        (s->fixed_charge_phases==1 || s->fixed_charge_phases==3) &&
        (!s->phase_switch_enabled || s->fixed_charge_phases==3) &&
        (s->fixed_charge_phases!=1 || s->max_charge_a<=16) &&
        (s->charge_phases==1 || s->charge_phases==3) && (s->manual_phases==1 || s->manual_phases==3) &&
        (!network_wallbox || s->wallbox_meter_host[0] || network_unconfigured || s->shell_http_control_enabled) &&
        (!s->phase_switch_enabled || s->max_charge_a<=16) &&
        (!s->evu_input_enabled || s->evu_limit_a==0 || range(s->evu_limit_a,s->min_charge_a,s->max_charge_a)) &&
        s->house_address>=1 && s->house_address<=247 &&
        (s->house_meter_baud==1200 || s->house_meter_baud==2400 || s->house_meter_baud==4800 || s->house_meter_baud==9600 || s->house_meter_baud==19200 || s->house_meter_baud==38400) &&
        s->house_xemex_coils>=1 && s->house_xemex_coils<=3 &&
        (!s->grid_guard_enabled || ((!strcmp(s->house_meter_type,"xemex") && s->house_xemex_coils==3) ||
            !strcmp(s->house_meter_type,"sdm630") || !strcmp(s->house_meter_type,"sdm630mct") ||
            !strcmp(s->house_meter_type,"shelly_gen2") || !strcmp(s->house_meter_type,"em24_tcp") ||
            (!strcmp(s->house_meter_type,"huawei") && s->huawei_enabled)));
}
bool settings_decode(const void *blob,size_t length,settings_t *out) {
    if(!blob || length<4) return false;
    uint32_t version; memcpy(&version,blob,4);
    size_t prefix;
    switch(version) {
        case 1: prefix=offsetof(settings_t,nominal_v); break;
        case 2: prefix=offsetof(settings_t,control_verified)+sizeof(bool); break;
        case 3: prefix=offsetof(settings_t,zero_reserve_w)+sizeof(float); break;
        case 4: prefix=offsetof(settings_t,xemex_coils)+sizeof(uint8_t); break;
        case 5: prefix=offsetof(settings_t,mqtt_state_json)+sizeof(bool); break;
        case 6: prefix=offsetof(settings_t,battery_reserve_soc)+sizeof(float); break;
        case 7: prefix=offsetof(settings_t,current_offset_a)+sizeof(float); break;
        case 8: prefix=offsetof(settings_t,phase_switch_enabled); break;
        case 9: prefix=offsetof(settings_t,expert_mode); break;
        case 10: prefix=offsetof(settings_t,mqtt_input_source); break;
        case 11: prefix=offsetof(settings_t,reserved_http_meter_enabled); break;
        case 12: prefix=offsetof(settings_t,battery_cloud_limit_w); break;
        case 13: prefix=offsetof(settings_t,reserved_feedback_source); break;
        case 14: prefix=offsetof(settings_t,house_meter_password); break;
        case 15: prefix=offsetof(settings_t,wallbox_meter_host); break;
        case 16: case 17: prefix=offsetof(settings_t,charge_plan_enabled); break;
        case 18: prefix=offsetof(settings_t,huawei_enabled); break;
        case 19: prefix=offsetof(settings_t,fixed_charge_phases); break;
        case 20: prefix=offsetof(settings_t,shell_limits_auto); break;
        case 21: prefix=offsetof(settings_t,phase_feedback_enabled); break;
        case 22: prefix=offsetof(settings_t,phase_feedback_closed_is_single); break;
        case 23: prefix=offsetof(settings_t,control_status_visible); break;
        case 24: prefix=offsetof(settings_t,basic_mode); break;
        case 25: prefix=offsetof(settings_t,opendtu_prefix); break;
        case 26: prefix=offsetof(settings_t,shell_rs485_interface); break;
        case 27: prefix=offsetof(settings_t,phase_actuator_type); break;
        case 28: prefix=offsetof(settings_t,phase_mqtt_output_enabled); break;
        case 29: prefix=offsetof(settings_t,phase_mqtt_true_three_phase); break;
        case 30: prefix=offsetof(settings_t,phase_output_transport); break;
        case 31: prefix=offsetof(settings_t,phase_feedback_count); break;
        case 32: prefix=offsetof(settings_t,phase_feedback_pin); break;
        case 33: prefix=offsetof(settings_t,heatpump_enabled); break;
        case 34: prefix=offsetof(settings_t,phase_feedback_source); break;
        case 35: prefix=offsetof(settings_t,sungrow_enabled); break;
        case 36: prefix=offsetof(settings_t,phase_contactor_reconfigure); break;
        case 37: prefix=offsetof(settings_t,shell_http_control_enabled); break;
        case 38: prefix=offsetof(settings_t,grid_backup_enabled); break;
        case 39: prefix=offsetof(settings_t,shell_native_fallback); break;
        case 40: prefix=offsetof(settings_t,plug_autostart_enabled); break;
        case EMS_SETTINGS_VERSION: prefix=sizeof(settings_t); break;
        default: return false;
    }
    /* Old structs include trailing alignment padding; never copy it over new defaults. */
    if(length!=((prefix+3)&~(size_t)3)) return false;
    settings_t next; settings_defaults(&next); memcpy(&next,blob,prefix);
    /* New-install defaults must not disable extras in older saved setups. */
    if(version<25)next.basic_mode=false;
    if(version<10)next.vehicle_soc_enabled=true;
    if(version<11)next.pv_display_enabled=true;
    if(version<39)next.grid_backup_enabled=false;
    if(version<40)next.shell_native_fallback=false;
    /* Boot stopped. Plug autostart needs a new, observed connection. */
    next.version=EMS_SETTINGS_VERSION; next.enabled=false;
    if(version<35&&next.phase_actuator_type==2){next.phase_feedback_source=2;next.phase_no_feedback_acknowledged=true;}
    if(version<33){
        /* A single contact's assignment was configurable in older firmware.
           Preserve it; changing it silently reverses the reported position. */
        /* These roles were fixed by older firmware, even if legacy blobs
           contained other values. Preserve the already-configurable Shell pins. */
        next.xemex_tx_pin=EMS_DEFAULT_METER_TX_PIN;next.xemex_rx_pin=EMS_DEFAULT_METER_RX_PIN;
        next.house_tx_pin=EMS_DEFAULT_HOUSE_TX_PIN;next.house_rx_pin=EMS_DEFAULT_HOUSE_RX_PIN;
        next.external_mode_input_pin=EMS_DEFAULT_MODE_INPUT_PIN;next.evu_input_pin=7;
        next.relay1_pin=EMS_DEFAULT_RELAY_PIN;
    }
    if(version<32){
        next.phase_feedback_count=next.phase_actuator_type==1?2:1;
        next.phase_shelly_pulse=next.phase_actuator_type==1;
        if(next.phase_actuator_type==1)next.phase_feedback_closed_is_single=false;
        if(next.phase_actuator_type!=2)next.phase_feedback_enabled=true;
        next.relay1_mode=next.phase_switch_enabled?3:0;
    }
#if defined(CONFIG_TEE_BOARD_ATOMS3_LITE) && CONFIG_TEE_BOARD_ATOMS3_LITE
    /* Retire the unavailable second local bus without losing credentials or
       unrelated settings. No network meter data means charging stays blocked. */
    if(!strcmp(next.wallbox_meter_type,"xemex")){strcpy(next.wallbox_meter_type,"shelly_gen2");next.wallbox_meter_host[0]=0;next.control_verified=false;}
#endif
    /* Keep the commissioned channel order of existing meters; new installs
       default to C=L1 so the downstream 3EM remains supplied in one-phase mode. */
    if(version<36)next.wallbox_shelly_reverse=phase_uses_voltage(&next)&&!strcmp(next.wallbox_meter_type,"shelly_gen2")&&!strcmp(next.wallbox_meter_host,next.phase_voltage_host);
    if(version<37){
        /* Only inactive conflicting defaults move; commissioned live inputs stay wired as before. */
#if defined(CONFIG_TEE_BOARD_ATOMS3_LITE) && CONFIG_TEE_BOARD_ATOMS3_LITE
        if(!next.external_mode_input_enabled&&next.external_mode_input_pin==1)next.external_mode_input_pin=EMS_DEFAULT_MODE_INPUT_PIN;
        if(!next.evu_input_enabled&&next.evu_input_pin==7)next.evu_input_pin=EMS_DEFAULT_EVU_INPUT_PIN;
#endif
        if(next.phase_feedback_source==0)next.phase_feedback_source=2;
        /* A bistable actuator cannot derive its position from a released pulse output. */
        if(next.phase_shelly_pulse){next.phase_switch_enabled=false;next.phase_contactor_reconfigure=true;}
    }
    next.charge_phases=next.phase_switch_enabled?3:next.fixed_charge_phases; next.manual_phases=next.charge_phases;
    if(version<8){next.price_kwh=.25f;next.solar_price_kwh=.08f;}
    if(version<7) {
        /* Translate old internal setpoints into desired measured amperes once.
           8 A is a provisional operating floor from this installation's reports. */
        next.current_offset_a=fminf(0.8f,fmaxf(0,next.max_charge_a-EMS_MIN_CHARGE_A));
        next.min_charge_a=fminf(next.max_charge_a,fmaxf(8,next.min_charge_a+next.current_offset_a));
        if(next.manual_current_a>0) next.manual_current_a=fminf(next.max_charge_a,next.manual_current_a+next.current_offset_a);
        next.pv_surplus_a=0; /* Live surplus is recalculated from fresh inputs. */
    }
    /* The measured, commissioned limit is configurable. Do not overwrite it
       with an assumed Shell minimum during loading. */
    if(!memchr(next.house_meter_type,0,sizeof(next.house_meter_type))) return false;
    if(version<5) {
        next.control_verified=false; /* Measurement role has changed; commissioning must be repeated. */
        if(!strcmp(next.house_meter_type,"sdm630") || !strcmp(next.house_meter_type,"sdm320")) {
            /* User clarified that the previously named SDM320 was an SDM230. */
            strcpy(next.wallbox_meter_type,!strcmp(next.house_meter_type,"sdm320")?"sdm230":next.house_meter_type);
            strcpy(next.house_meter_type,"tasmota"); next.meter_format=0;
            next.zero_feed_enabled=false;
        }
    }
    if(version<11) {
        next.relay_board_enabled=next.phase_switch_enabled;
        next.relay1_mode=next.phase_switch_enabled?3:0;

    }
    /* Retire direct ADC acquisition without losing network settings or energy.
       An old ADC-selected setup requires explicit commissioning of a real meter. */
    if(!memchr(next.wallbox_meter_type,0,sizeof(next.wallbox_meter_type))) return false;
    if(next.ads1115_enabled || !strcmp(next.wallbox_meter_type,"ads1115") || !strcmp(next.house_meter_type,"ads1115")) {
        next.ads1115_enabled=false; next.control_verified=false; next.mode=MODE_OFF;
        if(!strcmp(next.wallbox_meter_type,"ads1115")) strcpy(next.wallbox_meter_type,"xemex");
        if(!strcmp(next.house_meter_type,"ads1115")) {
            strcpy(next.house_meter_type,"tasmota");next.grid_guard_enabled=false;
            next.zero_feed_enabled=false;next.battery_protect=false;
        }
    }
    /* Removed house-meter extrapolation must never stay active invisibly. */
    if(!strcmp(next.house_meter_type,"sdm230") || !strcmp(next.house_meter_type,"sdm120")) {
        strcpy(next.house_meter_type,"tasmota");next.zero_feed_enabled=false;
        next.grid_guard_enabled=false;next.battery_protect=false;next.control_verified=false;
    }
    if(next.house_xemex_coils!=3) { next.house_xemex_coils=3;if(!strcmp(next.house_meter_type,"xemex"))next.control_verified=false; }
    if(version<32&&next.xemex_coils==2) { next.xemex_coils=1;next.control_verified=false; }
    /* Shelly Gen1 has no Modbus-TCP server. Existing selections move to the
       current 3-phase profile and fail safely until a compatible meter is selected. */
    if(!strcmp(next.house_meter_type,"shelly_gen1")) {
        strcpy(next.house_meter_type,"shelly_gen2");next.zero_feed_enabled=false;
        next.grid_guard_enabled=false;next.battery_protect=false;next.control_verified=false;
    }
    if(!strcmp(next.wallbox_meter_type,"shelly_gen1")) {
        strcpy(next.wallbox_meter_type,"shelly_gen2");next.control_verified=false;next.mode=MODE_OFF;
    }
    next.house_meter_password[0]=0;next.wallbox_meter_password[0]=0;
    next.wallbox_address=1;next.power_factor=1;
    next.reserved_http_meter_enabled=false;next.reserved_http_meter_host[0]=0;next.reserved_feedback_source=0;
    next.wallbox_rts_pin=next.xemex_rts_pin=next.house_rts_pin=-1;
    settings_fixed_pins(&next);
    settings_basic_mode(&next);
    if(next.plug_autostart_mode==MODE_PV && (next.basic_mode || !next.zero_feed_enabled))next.plug_autostart_mode=MODE_MANUAL;
    if(!settings_valid(&next)) return false;
    *out=next; return true;
}
bool settings_apply_live(settings_t *runtime,const settings_t *before,const settings_t *after) {
    /* Compare saved configuration, not the active mode/current. A tariff-only
       save (including an unchanged full form) must never interrupt charging. */
    /* Compare fields explicitly: padding and unused bytes after string NULs
       must not turn an unchanged form into a restart request. */
#define SAME(field) if(before->field!=after->field) return false
#define TEXT_SAME(field) if(strcmp(before->field,after->field)) return false
    TEXT_SAME(wifi_ssid); TEXT_SAME(wifi_password); TEXT_SAME(mqtt_uri);
    TEXT_SAME(mqtt_username); TEXT_SAME(mqtt_password); TEXT_SAME(mqtt_prefix);
    TEXT_SAME(house_meter_type);
    TEXT_SAME(wallbox_meter_type);
    SAME(version); SAME(shell_http_control_enabled); SAME(wallbox_shelly_reverse); SAME(wallbox_tx_pin); SAME(wallbox_rx_pin); SAME(wallbox_rts_pin);
    SAME(shell_rs485_interface); SAME(meter_rs485_interface); SAME(house_rs485_interface);
    TEXT_SAME(shell_rs485_host); TEXT_SAME(meter_rs485_host); TEXT_SAME(house_rs485_host);
    SAME(xemex_tx_pin); SAME(xemex_rx_pin); SAME(xemex_rts_pin);
    SAME(wallbox_address); SAME(xemex_address);
    SAME(min_charge_a); SAME(nominal_v); SAME(power_factor);
    SAME(xemex_coils); SAME(meter_baud); SAME(meter_format); SAME(mqtt_state_json);
    SAME(current_offset_a);
    SAME(phase_switch_enabled); SAME(phase_feedback_enabled); SAME(fixed_charge_phases);
    SAME(phase_feedback_source);SAME(phase_voltage_protocol);TEXT_SAME(phase_voltage_host);
    SAME(phase_feedback_closed_is_single); SAME(phase_actuator_type);
    SAME(phase_shelly_model); SAME(phase_shelly_true_three_phase);
    SAME(status_led_pin);
    TEXT_SAME(phase_shelly_host); TEXT_SAME(phase_shelly_password);
    TEXT_SAME(phase_output_password);
    TEXT_SAME(phase_mqtt_topic);
    SAME(phase_output_transport); SAME(phase_output_switch_id); TEXT_SAME(phase_output_host);
    SAME(external_mode_input_enabled); SAME(evu_input_enabled);
    SAME(external_mode_input_pin); SAME(evu_input_pin);
    SAME(house_tx_pin); SAME(house_rx_pin); SAME(house_rts_pin);
    SAME(house_address); SAME(house_meter_baud); SAME(house_meter_format); SAME(house_xemex_coils);
    SAME(relay_board_enabled); SAME(relay_active_low); SAME(mqtt_enabled);
    SAME(relay1_pin); SAME(relay1_mode);
    SAME(heatpump_enabled);SAME(heatpump_publish_enabled);TEXT_SAME(heatpump_source);TEXT_SAME(heatpump_host);
    SAME(sungrow_enabled);SAME(sungrow_pv);SAME(sungrow_battery);SAME(sungrow_profile);SAME(sungrow_unit_id);SAME(sungrow_port);
    TEXT_SAME(sungrow_host);TEXT_SAME(sungrow_model);
    TEXT_SAME(heatpump_input_topic);TEXT_SAME(heatpump_output_topic);
    if(before->mqtt_input_source==2||after->mqtt_input_source==2){
        SAME(mqtt_input_source);TEXT_SAME(opendtu_prefix);TEXT_SAME(opendtu_pv_topic);TEXT_SAME(opendtu_pv_valid_topic);
        SAME(battery_protect);SAME(pv_display_enabled);
    }


#undef SAME
#undef TEXT_SAME
    if(!range(after->price_kwh,0,10)||!range(after->solar_price_kwh,0,10)) return false;
    /* These readers and control limits are evaluated by existing background
       tasks. They need no UART, GPIO or MQTT-client reconstruction. Preserve
       automatically learned runtime limits when their saved fields did not
       change (e.g. a price-only save). */
#define LIVE(field) if(before->field!=after->field) runtime->field=after->field
#define TEXT_LIVE(field) if(strcmp(before->field,after->field)) strcpy(runtime->field,after->field)
    LIVE(vehicle_manual_soc_prompt);
    LIVE(vehicle_fixed_profile);
    LIVE(grid_limit_a); LIVE(max_charge_a); LIVE(zero_feed_enabled); LIVE(zero_reserve_w);
    TEXT_LIVE(house_meter_host); TEXT_LIVE(house_power_path);
    LIVE(grid_guard_enabled); LIVE(evu_limit_a);
    LIVE(grid_backup_enabled);
    LIVE(shell_native_fallback);
    LIVE(plug_autostart_enabled); LIVE(plug_autostart_mode);
    LIVE(shell_limits_auto); TEXT_LIVE(shell_setup_host);
    LIVE(huawei_enabled); LIVE(huawei_battery); LIVE(huawei_pv); LIVE(huawei_unit_id); TEXT_LIVE(huawei_host);
    LIVE(opendtu_current_positive_discharge);
#undef LIVE
#undef TEXT_LIVE
    runtime->manual_current_a=fminf(runtime->manual_current_a,runtime->max_charge_a);
    runtime->price_kwh=after->price_kwh;
    runtime->evcc_feature_enabled=after->evcc_feature_enabled;
    runtime->solar_price_kwh=after->solar_price_kwh;
    runtime->battery_protect=after->battery_protect;
    runtime->battery_reserve_soc=after->battery_reserve_soc;
    runtime->battery_cloud_limit_w=after->battery_cloud_limit_w;
    runtime->battery_assist_limit_w=after->battery_assist_limit_w;
    runtime->pv_allocation_enabled=after->pv_allocation_enabled; runtime->pv_priority=after->pv_priority;
    runtime->pv_house_priority_w=after->pv_house_priority_w; runtime->pv_car_priority_w=after->pv_car_priority_w;
    runtime->expert_mode=after->expert_mode;
    runtime->basic_mode=after->basic_mode;
    runtime->control_status_visible=after->control_status_visible;
    runtime->vehicle_soc_enabled=after->vehicle_soc_enabled;
    runtime->pv_display_enabled=after->pv_display_enabled;
    runtime->homeassistant_enabled=after->homeassistant_enabled;
    runtime->mqtt_input_source=after->mqtt_input_source;
    runtime->charge_plan_enabled=after->charge_plan_enabled;
    /* Only the expert output API can change these, stopped and serialized. */
    runtime->phase_mqtt_output_enabled=after->phase_mqtt_output_enabled;
    runtime->phase_mqtt_true_three_phase=after->phase_mqtt_true_three_phase;
    strcpy(runtime->wallbox_meter_host,after->wallbox_meter_host);
    settings_basic_mode(runtime);
    return true;
}
int relay_output_level(bool active_low,bool energized) { return active_low?!energized:energized; }

bool phase_fault_reset_allowed(bool faulted,bool gpio_ready,bool feedback_required,
                               unsigned observed,bool relay_on,bool measurement_fresh,
                               const float actual[3]) {
    if(!faulted || !gpio_ready || relay_on || !measurement_fresh ||
       !phase_feedback_matches(feedback_required,observed,3)) return false;
    for(unsigned p=0;p<3;p++)
        if(!isfinite(actual[p]) || actual[p]<0 || actual[p]>=1) return false;
    return true;
}

bool current_calibration_step(current_calibration_t *c,settings_t *s,bool permitted,
    float target,const float actual[3],int64_t sample_at,int64_t now) {
    /* Learn slowly from an unchanged mid-range setpoint. Never search for the
       minimum or move the user's request. No learning from PV, starts, stops,
       stale data, limiting inputs, or phase transitions. */
    float low=INFINITY,high=-INFINITY,sum=0;
    for(unsigned p=0;p<3;p++) { if(!range(actual[p],1,63))permitted=false;low=fminf(low,actual[p]);high=fmaxf(high,actual[p]);sum+=actual[p]; }
    float mean=sum/3;
    permitted=permitted && s->enabled && s->mode==MODE_MANUAL && s->charge_phases==3 &&
        fresh(now,sample_at,EMS_METER_TTL) &&
        range(target,s->min_charge_a+1.5f,s->max_charge_a-.5f) &&
        target-s->current_offset_a>s->min_charge_a+.25f &&
        low>=s->min_charge_a && high-low<=.6f && fabsf(mean-target)<=1.5f;
    if(!permitted) { c->since=0;c->samples=0;c->sum=0;return false; }
    if(!c->since || fabsf(c->target-target)>.02f || now<c->since || now-c->last_sample>EMS_METER_TTL) {
        c->since=now;c->target=target;c->samples=0;c->sum=0;c->lowest=mean;c->highest=mean;
    }
    if(sample_at<=c->last_sample)return false;
    c->last_sample=sample_at;c->lowest=fminf(c->lowest,mean);c->highest=fmaxf(c->highest,mean);
    if(c->highest-c->lowest>.4f) { c->since=0;c->samples=0;c->sum=0;return false; }
    c->sum+=mean;c->samples++;
    if(now-c->since<120000 || c->samples<60)return false;
    float error=(float)(c->sum/c->samples)-target;
    c->since=0;c->samples=0;c->sum=0;
    if(fabsf(error)<=.15f)return false;
    float offset=fminf(2,fmaxf(0,s->current_offset_a+fminf(.05f,fmaxf(-.05f,error*.1f))));
    offset=fminf(offset,fmaxf(0,s->min_charge_a-EMS_MIN_CHARGE_A));
    if(fabsf(offset-s->current_offset_a)<.001f)return false;
    s->current_offset_a=offset;c->adjustments++;return true;
}

bool reconstruct_currents(float values[3],unsigned coils) {
    if(coils<1 || coils>3) return false;
    float sum=0;
    for(unsigned i=0;i<coils;i++) { if(!range(values[i],0,999)) return false; sum+=values[i]; }
    for(unsigned i=coils;i<3;i++) values[i]=coils==2?values[1]:sum/coils;
    return true;
}
bool wallbox_inactive_phase_current(const settings_t *s,const float actual[3]) {
    const sdm_profile_t *profile=sdm_profile(s->wallbox_meter_type);
    bool measured_three=(!strcmp(s->wallbox_meter_type,"xemex")&&s->xemex_coils==3) ||
        (profile&&profile->phases==3) || !strcmp(s->wallbox_meter_type,"shelly_gen2") ||
        !strcmp(s->wallbox_meter_type,"em24_tcp");
    bool measured_two=!strcmp(s->wallbox_meter_type,"xemex")&&s->xemex_coils==2;
    /* With two coils L2 is real, L3 follows L2 only for the energy estimate. */
    return s->charge_phases==1 && ((measured_three&&(actual[1]>=1||actual[2]>=1))||(measured_two&&actual[1]>=1));
}
static bool phase_voltage_override_active;
static float phase_voltage_values[3];
void ems_phase_voltage_override(const float values[3],bool enabled){
    phase_voltage_override_active=false;
    if(!enabled||!values)return;
    for(unsigned i=0;i<3;i++)if(!range(values[i],180,270))return;
    memcpy(phase_voltage_values,values,sizeof(phase_voltage_values));phase_voltage_override_active=true;
}
bool ems_phase_voltage_active(void){return phase_voltage_override_active;}
float ems_phase_voltage_sum(const settings_t *s,unsigned phases){
    if(phases<1||phases>3)return NAN;
    if(!phase_voltage_override_active)return s->nominal_v*phases;
    float sum=0;for(unsigned i=0;i<phases;i++)sum+=phase_voltage_values[i];return sum;
}
float estimated_charge_power(const settings_t *s,const float currents[3]) {
    float sum=0,peak=0;
    for(int p=0;p<s->charge_phases;p++) {
        if(!range(currents[p],0,999)) return NAN;
        sum+=currents[p]; peak=fmaxf(peak,currents[p]);
    }
    /* Match the dashboard idle threshold. Do not integrate the Xemex idle
       current floor as fictitious car charging; raw current stays available. */
    if(peak<1)return 0;
    if(!phase_voltage_override_active)return sum*s->nominal_v*s->power_factor;
    float watts=0;for(unsigned p=0;p<s->charge_phases;p++)watts+=currents[p]*phase_voltage_values[p];
    return watts*s->power_factor;
}
float solar_current(const settings_t *s,const float actual[3],float grid_w) {
    if(!isfinite(grid_w)) return 0;
    for(int p=0;p<s->charge_phases;p++) if(!range(actual[p],0,999)) return 0;
    float sum=0,peak=0; for(int p=0;p<s->charge_phases;p++) {sum+=actual[p];peak=fmaxf(peak,actual[p]);}
    if(peak<1)sum=0; /* Use the same idle floor as the EV power calculation. */
    float current=sum/s->charge_phases-(grid_w-s->zero_reserve_w)/(ems_phase_voltage_sum(s,s->charge_phases));
    if(phase_voltage_override_active){float watts=0;if(peak>=1)for(unsigned p=0;p<s->charge_phases;p++)watts+=actual[p]*phase_voltage_values[p];current=(watts-grid_w+s->zero_reserve_w)/ems_phase_voltage_sum(s,s->charge_phases);}
    return fmaxf(0,fminf(s->max_charge_a,current));
}
static float pv_car_share_w(const settings_t *s,float budget,float soc,unsigned phases) {
    float car=budget;
    if(s->pv_priority==0) car=fmaxf(0,budget-(soc>=99?0:s->pv_house_priority_w));
    else if(s->pv_priority==1) {
        float limit=s->pv_car_priority_w,minimum=s->min_charge_a*ems_phase_voltage_sum(s,phases);
        /* 8.7 A rounds the tested 6 kW minimum to 6003 W. Do not make a
           displayed 6 kW ceiling unreachable because of these three watts. */
        if(limit>=minimum-5 && limit<minimum)limit=minimum;
        car=fminf(budget,limit);
    }
    else if(s->pv_priority==2 && soc<99)
        car=budget*s->pv_car_priority_w/(s->pv_house_priority_w+s->pv_car_priority_w);
    return car;
}
/* Reconstruct the PV budget after household consumption from independent
   meters. Battery discharge is never counted as new solar generation. Only
   the EV load is controlled; this is not an inverter charge-power command. */
float pv_allocation_grid(const settings_t *s,const float actual[3],float grid_w,
                               float charge_w,float discharge_w,float soc,bool battery_fresh) {
    if(!s->pv_allocation_enabled || !s->battery_protect || !s->zero_feed_enabled ||
       !battery_fresh || !range(charge_w,0,30000) || !range(discharge_w,0,12000) ||
       !range(soc,0,100) || !isfinite(grid_w)) return grid_w;
    float ev=estimated_charge_power(s,actual);
    if(!isfinite(ev)) return grid_w;
    float existing=ev-grid_w-discharge_w+s->zero_reserve_w;
    /* Feed the allocation into the established ramp/battery allowance logic.
       Do not clamp to the present phase limit here: phase selection needs the
       complete budget to decide whether three phases are appropriate. */
    return grid_w+existing-pv_car_share_w(s,fmaxf(0,existing+charge_w),soc,s->charge_phases);
}

static float pv_start_threshold_phases(const settings_t *s,unsigned phases) {
    float threshold=fminf(s->max_charge_a,s->min_charge_a+ems_param(EP_PV_START_MARGIN));
    if(s->pv_allocation_enabled && s->battery_protect && s->zero_feed_enabled && s->pv_priority==1) {
        float limit=s->pv_car_priority_w/ems_phase_voltage_sum(s,phases);
        if(isfinite(limit) && limit>=s->min_charge_a-0.01f)
            threshold=fminf(threshold,fmaxf(s->min_charge_a,limit));
    }
    return threshold;
}

float pv_start_threshold(const settings_t *s) {
    return pv_start_threshold_phases(s,s->charge_phases);
}

unsigned pv_desired_phases(const settings_t *s,float surplus) {
    float three_min=s->min_charge_a*ems_phase_voltage_sum(s,3);
    float down=three_min*s->power_factor-300;
    float up=fmaxf(6300,down+800);
    /* A 6 kW car-priority ceiling must allow the return to three phases. */
    if(s->pv_allocation_enabled && s->pv_priority==1 && s->pv_car_priority_w>=three_min-5)
        up=fminf(up,fmaxf(three_min,s->pv_car_priority_w));
    if(isfinite(surplus)) {
        if(s->charge_phases==3 && surplus<down && surplus>=s->min_charge_a*ems_phase_voltage_sum(s,1))return 1;
        if(s->charge_phases==1 && surplus+5>=up)return 3;
    }
    return s->charge_phases;
}

float pv_phase_budget_w(const settings_t *s,float measured,float allocated_grid,battery_power_t power,
                        float soc,bool soc_fresh,bool assist,bool cloud) {
    float reserve=s->battery_protect?(power.fresh?power.discharge_w:EMS_BATTERY_DISCHARGE_MAX_W):0;
    float allowance=0;
    if(s->battery_protect && power.fresh && soc_fresh && soc>s->battery_reserve_soc) {
        if(assist)allowance=s->battery_assist_limit_w;
        else if(cloud)allowance=fminf(power.discharge_w,s->battery_cloud_limit_w);
    }
    return measured-allocated_grid+s->zero_reserve_w-reserve+allowance;
}

/* Solar-only idle preview. A fresh generation reading can cap export or
   battery charging supplied by another source. Neither battery assistance
   nor an allowed grid import is solar energy. */
float pv_idle_preview_kw(const settings_t *s,float grid_w,battery_power_t power,float soc,bool soc_fresh,
                         float generation_w,bool evu,const float house_a[3],float vehicle_limit_w,unsigned *preview_phases) {
    *preview_phases=0;
    if(s->enabled||s->basic_mode||!s->zero_feed_enabled||!isfinite(grid_w))return NAN;
    if(generation_w==0)return 0;
    if(s->battery_protect&&!power.fresh)return NAN;
    bool allocate=s->battery_protect&&s->pv_allocation_enabled;
    if(allocate&&!soc_fresh)return NAN;
    float solar=-grid_w-(power.fresh?power.discharge_w:0);
    if(allocate)solar+=power.charge_w;
    if(isfinite(generation_w))solar=fminf(solar,generation_w);
    solar=fmaxf(0,solar+fminf(0,s->zero_reserve_w));
    unsigned phases=s->phase_switch_enabled?s->charge_phases:s->fixed_charge_phases;
    float budget=allocate?pv_car_share_w(s,solar,soc,phases):solar;
    if(s->phase_switch_enabled) {
        phases=pv_desired_phases(s,fminf(budget,vehicle_limit_w));
        if(allocate)budget=pv_car_share_w(s,solar,soc,phases);
    }
    float voltage=ems_phase_voltage_sum(s,phases);
    if(!isfinite(voltage)||voltage<=0||!isfinite(budget))return NAN;
    float amps=fminf(s->max_charge_a,budget/voltage);
    if(amps+0.0001f<pv_start_threshold_phases(s,phases))return 0;
    amps=fminf(amps,vehicle_limit_w/voltage);
    if(s->evu_input_enabled&&evu)amps=fminf(amps,s->evu_limit_a);
    if(s->grid_guard_enabled) {
        if(house_a)for(unsigned p=0;p<phases;p++)amps=fminf(amps,s->grid_limit_a-house_a[p]);
        else amps=fminf(amps,EMS_GRID_FALLBACK_W/(voltage*s->power_factor));
    }
    if(amps<s->min_charge_a)return 0;
    *preview_phases=phases;
    return amps*voltage*s->power_factor/1000;
}

float battery_solar_current(const settings_t *s,const float actual[3],float grid_w,float soc,bool battery_fresh,float discharge_w,bool discharge_fresh) {
    if(!s->battery_protect) return solar_current(s,actual,grid_w);
    (void)soc; (void)battery_fresh; /* Reserve blocks battery support, never genuine PV. */
    /* Grid power already includes inverter output. When the battery must be
       spared, remove its measured discharge from apparent PV surplus. If that
       telemetry is stale, reserve the full rated 4 kW conservatively. */
    float reserve=discharge_fresh&&range(discharge_w,0,12000)?discharge_w:EMS_BATTERY_DISCHARGE_MAX_W;
    return solar_current(s,actual,grid_w+reserve);
}
bool parse_number(const char *text, double lo, double hi, double *out) {
    if (!text || !*text) return false;
    errno=0; char *end; double value=strtod(text,&end);
    if (end==text || errno) return false;
    while (isspace((unsigned char)*end)) end++;
    if (*end || !range(value,lo,hi)) return false;
    *out=value; return true;
}
float battery_assisted_current(const settings_t *s,const float actual[3],float grid_w,float soc,bool valid,float discharge_w,bool discharge_fresh,bool allow,bool charging) {
    float protected=battery_solar_current(s,actual,grid_w,soc,valid,discharge_w,discharge_fresh);
    if(!allow || !s->battery_protect) return protected;
    if(!valid || !range(soc,0,100) || soc<=s->battery_reserve_soc) return protected;
    if(!discharge_fresh || !range(discharge_w,0,12000)) return protected;
    /* Before charging, add only the unused part of the configured battery
       allowance. Once charging, remove discharge above that allowance. */
    float adjusted_grid=charging
        ? grid_w+fmaxf(0,discharge_w-s->battery_assist_limit_w)
        : grid_w+discharge_w-s->battery_assist_limit_w;
    return solar_current(s,actual,adjusted_grid);
}
static void battery_buffer_reset(battery_buffer_t *buffer) {
    memset(buffer,0,sizeof(*buffer));
}
battery_power_t battery_power_normalize(float charge,float discharge,int64_t charge_at,int64_t discharge_at,int64_t now,int64_t ttl) {
    battery_power_t power={0};
    if(!fresh(now,charge_at,ttl)||!fresh(now,discharge_at,ttl)||!range(charge,0,30000)||!range(discharge,0,12000))return power;
    power.fresh=true;power.conflicting=charge>50&&discharge>50;
    /* MQTT sends the two directions separately. Prefer the newer direction
       during a transition; simultaneous samples represent one net flow. */
    if(power.conflicting&&charge_at!=discharge_at)power.net_w=charge_at>discharge_at?charge:-discharge;
    else power.net_w=charge-discharge;
    power.charge_w=fmaxf(0,power.net_w);power.discharge_w=fmaxf(0,-power.net_w);return power;
}
static float battery_response_current(int64_t *response_at,const settings_t *s,const float actual[3],float grid_w,
    float protected,float discharge,float allowance,float minimum,int64_t now) {
    float observed=solar_current(s,actual,grid_w+fmaxf(0,discharge-allowance));
    float possible=fminf(s->max_charge_a,protected+allowance/(ems_phase_voltage_sum(s,s->charge_phases)));
    if(observed>=minimum||possible<minimum){*response_at=0;return observed;}
    /* The vehicle can still be ramping below the minimum request while the
       inverter already covers it. Judge the response by the measured grid
       balance, rather than treating a slow vehicle as a failed battery.
       Preserve only the minimum request, with confirmed discharge and enough
       configured headroom. Persistent grid import still expires below. */
    if(discharge>50 && grid_w+fmaxf(0,discharge-allowance)<=100) {
        *response_at=0;return fmaxf(observed,fminf(minimum,possible));
    }
    if(!*response_at)*response_at=now;
    /* Allow one bounded inverter/telemetry response interval. A battery that
       fails to supply power must not turn into unlimited grid charging. */
    return now>=*response_at&&now-*response_at<EMS_BATTERY_RESPONSE_MS?minimum:observed;
}
float battery_cloud_current(battery_buffer_t *buffer,const settings_t *s,
                            const float actual[3],float grid_w,float soc,
                            bool battery_fresh,float discharge_w,bool discharge_fresh,
                            bool enabled,bool charging,float minimum_a,int64_t now) {
    float protected=battery_solar_current(s,actual,grid_w,soc,battery_fresh,discharge_w,discharge_fresh);
    if(!buffer) return protected;
    /* A pause or missing control/input interval is not continuous PV recovery.
       Preserve the original cloud deadline, but restart recovery validation. */
    if(buffer->last_at>0 && (now<buffer->last_at || now-buffer->last_at>5000))buffer->recovery_at=0;
    buffer->last_at=now;
    buffer->active=false;
    buffer->remaining_ms=buffer->started&&now>=buffer->started_at&&now-buffer->started_at<EMS_BATTERY_BUFFER_MS?(uint32_t)(EMS_BATTERY_BUFFER_MS-(now-buffer->started_at)):0;
    if(!enabled || !s->battery_protect || !battery_fresh || !range(soc,0,100) ||
       soc<=s->battery_reserve_soc || !range(minimum_a,EMS_MIN_CHARGE_A,63)) {
        buffer->cloud_response_at=0;buffer->recovery_at=0;return protected;
    }
    if(!charging){buffer->recovery_at=0;return protected;} /* A restart/phase pause does not refill the timer. */
    /* A full minute of PV-only operation rearms the complete cloud allowance.
       Short sunny gaps therefore do not create an unlimited repeated drain. */
    if(protected>=minimum_a) {
        if(buffer->started) {
            if(buffer->recovery_at<=0) buffer->recovery_at=now;
            if(now>=buffer->recovery_at && now-buffer->recovery_at>=EMS_BATTERY_BUFFER_RECOVERY_MS)
                battery_buffer_reset(buffer);
        }
        return protected;
    }
    buffer->recovery_at=0;
    if(!buffer->started) {buffer->started=true;buffer->started_at=now;}
    if(now<buffer->started_at || now-buffer->started_at>=EMS_BATTERY_BUFFER_MS) return protected;
    buffer->remaining_ms=(uint32_t)(EMS_BATTERY_BUFFER_MS-(now-buffer->started_at));
    if(!discharge_fresh || !range(discharge_w,0,12000)) return protected;
    /* Remove discharge above the configured cloud-buffer allowance from the
       apparent PV surplus before calculating current. */
    float supported=battery_response_current(&buffer->cloud_response_at,s,actual,grid_w,protected,discharge_w,s->battery_cloud_limit_w,minimum_a,now);
    supported=fminf(minimum_a,supported);
    buffer->active=supported>=minimum_a && supported>protected+0.05f;
    return supported;
}
float battery_support_current(battery_buffer_t *buffer,const settings_t *s,const float actual[3],float grid_w,float soc,
    bool soc_fresh,float discharge,bool power_fresh,bool cloud,bool assist,bool charging,float minimum,int64_t now) {
    float available=battery_cloud_current(buffer,s,actual,grid_w,soc,soc_fresh,discharge,power_fresh,cloud,charging,minimum,now);
    buffer->assist_active=false;
    if(!assist||!s->battery_protect||!soc_fresh||!power_fresh||!range(soc,0,100)||soc<=s->battery_reserve_soc){buffer->assist_response_at=0;return available;}
    float supported=battery_assisted_current(s,actual,grid_w,soc,soc_fresh,discharge,power_fresh,true,charging);
    float protected=battery_solar_current(s,actual,grid_w,soc,soc_fresh,discharge,power_fresh);
    if(!charging) {
        if(protected>=minimum)buffer->assist_response_at=0;
        else if(buffer->assist_response_at>0&&now-buffer->assist_response_at>=EMS_BATTERY_RESPONSE_MS)
            supported=protected; /* No automatic retry loop after refused battery power. */
    }
    if(charging) {
        supported=battery_response_current(&buffer->assist_response_at,s,actual,grid_w,protected,discharge,s->battery_assist_limit_w,minimum,now);
    }
    buffer->assist_active=charging&&supported>available+0.05f;
    return fmaxf(available,supported);
}
float pv_ramp_available_phases(float available,float target,const float actual[3],unsigned phases) {
    if(phases!=1 && phases!=3) return 0;
    if(target<=0) return available; /* start threshold uses actual surplus */
    float sum=0,peak=0;
    for(unsigned p=0;p<phases;p++) { if(!range(actual[p],0,999)) return 0; sum+=actual[p]; peak=fmaxf(peak,actual[p]); }
    /* Limit only upward movement ahead of the measured vehicle. A slow EV
       start must not fabricate a PV shortage below the existing request.
       Genuine energy deficits still pass through the outer minimum. */
    return fminf(available,peak<1?target:fmaxf(target,sum/phases+ems_param(EP_PV_LEAD)));
}
float pv_ramp_available(float available,float target,const float actual[3]) {
    return pv_ramp_available_phases(available,target,actual,3);
}
static void pv_stop(pv_control_t *c,int64_t now) {
    if(c->target_a>0) { c->stopped=true; c->stopped_at=now; }
    c->target_a=0; c->above_at=-1; c->below_at=-1; c->wait_ms=0;
}
void pv_control_step_timed(pv_control_t *c,bool permitted,float available,float minimum,float maximum,float start_threshold,int64_t start_delay,int64_t now) {
    bool clock_reset=c->initialized && now<c->last_at;
    bool stalled=c->initialized && now-c->last_at>5000;
    if(!c->initialized || clock_reset) {
        memset(c,0,sizeof(*c)); c->initialized=true; c->above_at=-1; c->below_at=-1;
        /* A reset needs fresh start validation, not a fabricated PV deficit. */
    }
    c->last_at=now; c->wait_ms=0;
    if(!permitted || stalled || !range(available,0,63) || !range(minimum,6,63) || !range(maximum,minimum,63) || !range(start_threshold,minimum,maximum)) {
        bool was_running=c->target_a>0;pv_stop(c,now);
        if(was_running){c->stopped=false;c->stopped_at=0;}
        c->phase=PV_BLOCKED; return;
    }
    /* A live ceiling takes effect even between adjustment intervals and when
       its reduction is smaller than the normal regulation deadband. */
    c->target_a=fminf(c->target_a,maximum);
    if(c->target_a<=0) {
        if(available+0.0001f<start_threshold)c->above_at=-1;
        else if(c->above_at<0)c->above_at=now;
        if(c->stopped && now-c->stopped_at<ems_param_ms(EP_PV_COOLDOWN)) {
            c->phase=PV_COOLDOWN;
            c->wait_ms=(uint32_t)(ems_param_ms(EP_PV_COOLDOWN)-(now-c->stopped_at)); return;
        }
        if(available+0.0001f<start_threshold) { c->above_at=-1; c->phase=PV_WAITING; return; }
        if(c->above_at<0) c->above_at=now;
        if(now-c->above_at<start_delay) {
            c->phase=PV_STARTING; c->wait_ms=(uint32_t)(start_delay-(now-c->above_at)); return;
        }
        c->target_a=start_threshold; c->adjusted_at=now; c->below_at=-1; c->stopped=false; c->phase=PV_RUNNING;
        return;
    }
    if(available<minimum-ems_param(EP_PV_DEFICIT)) {
        if(c->below_at<0) c->below_at=now;
        if(now-c->below_at>=ems_param_ms(EP_PV_STOP)) {
            pv_stop(c,now); c->phase=PV_COOLDOWN; c->wait_ms=(uint32_t)ems_param_ms(EP_PV_COOLDOWN); return;
        }
        c->phase=PV_STOPPING; c->wait_ms=(uint32_t)(ems_param_ms(EP_PV_STOP)-(now-c->below_at));
    } else { c->below_at=-1; c->phase=PV_RUNNING; }
    float desired=fmaxf(minimum,fminf(maximum,available));
    /* Increase twice as often; retain the proven downward timing. The caller
       still caps the request to 1 A ahead of measured vehicle current. */
    int64_t adjust_interval=ems_param_ms(desired>c->target_a?EP_PV_UP:EP_PV_DOWN);
    if(now-c->adjusted_at>=adjust_interval) {
        if(fabsf(desired-c->target_a)>=ems_param(EP_PV_DEADBAND)) c->target_a=fminf(desired,c->target_a+ems_param(EP_PV_STEP));
        c->adjusted_at=now;
    }
}
void pv_control_step_threshold(pv_control_t *c,bool permitted,float available,float minimum,float maximum,float start_threshold,int64_t now) {
    pv_control_step_timed(c,permitted,available,minimum,maximum,start_threshold,EMS_PV_START_MS,now);
}
void pv_control_step(pv_control_t *c,bool permitted,float available,float minimum,float maximum,int64_t now) {
    pv_control_step_threshold(c,permitted,available,minimum,maximum,fminf(maximum,minimum+ems_param(EP_PV_START_MARGIN)),now);
}
bool pv_control_takeover(pv_control_t *c,bool permitted,float previous,
                         const float actual[3],unsigned phases,float minimum,float maximum,int64_t now) {
    if(!permitted || (phases!=1 && phases!=3) || !range(previous,minimum,maximum))return false;
    float sum=0;
    for(unsigned p=0;p<phases;p++){if(!range(actual[p],0,999))return false;sum+=actual[p];}
    if(sum/phases<1)return false; /* idle/unplugged must retain the normal start delay */
    memset(c,0,sizeof(*c));c->initialized=true;c->last_at=c->adjusted_at=now;
    c->above_at=c->below_at=-1;c->phase=PV_RUNNING;
    c->target_a=fmaxf(minimum,fminf(previous,sum/phases));
    return true;
}

static uint32_t control_memory_checksum(const control_memory_t *memory) {
    const uint8_t *bytes=(const uint8_t *)memory;uint32_t value=2166136261u;
    for(size_t i=0;i<offsetof(control_memory_t,checksum);i++)value=(value^bytes[i])*16777619u;
    return value;
}
void control_memory_capture(control_memory_t *m,const battery_buffer_t *b,const pv_control_t *pv,bool cloud,bool assist,int64_t now,int64_t epoch) {
    memset(m,0,sizeof(*m));m->version=1;m->flags=(cloud?1u:0u)|(assist?2u:0u)|(b->started?4u:0u);
    int64_t left=b->started?EMS_BATTERY_BUFFER_MS-(now-b->started_at):0;
    m->cloud_ms=(uint32_t)fmax(0,fmin(EMS_BATTERY_BUFFER_MS,left));
    left=pv->stopped&&pv->target_a<=0?ems_param_ms(EP_PV_COOLDOWN)-(now-pv->stopped_at):0;
    m->cooldown_ms=(uint32_t)fmax(0,fmin(ems_param_ms(EP_PV_COOLDOWN),left));
    if(epoch>0){if(m->cloud_ms)m->cloud_epoch_ms=epoch+m->cloud_ms;if(m->cooldown_ms)m->cooldown_epoch_ms=epoch+m->cooldown_ms;}
    m->checksum=control_memory_checksum(m);
}
bool control_memory_valid(const control_memory_t *m,size_t size) {
    return m&&size==sizeof(*m)&&m->version==1&&m->flags<8&&m->cloud_ms<=3600000u&&m->cooldown_ms<=3600000u&&
        m->cloud_epoch_ms>=0&&m->cooldown_epoch_ms>=0&&m->checksum==control_memory_checksum(m);
}
void control_memory_restore(const control_memory_t *m,battery_buffer_t *b,pv_control_t *pv,int64_t now,int64_t epoch) {
    memset(b,0,sizeof(*b));memset(pv,0,sizeof(*pv));
    /* Never restore an active current request. Only preferences and deadlines. */
    if(m->flags&4u){
        int64_t left=epoch>0&&m->cloud_epoch_ms>0?m->cloud_epoch_ms-epoch:0;
        b->remaining_ms=(uint32_t)fmax(0,fmin(EMS_BATTERY_BUFFER_MS,fmin(m->cloud_ms,left)));b->started=true;
        b->started_at=now-(EMS_BATTERY_BUFFER_MS-b->remaining_ms);
    }
    int64_t left=epoch>0&&m->cooldown_epoch_ms>0?m->cooldown_epoch_ms-epoch:m->cooldown_ms;
    left=(int64_t)fmax(0,fmin(ems_param_ms(EP_PV_COOLDOWN),fmin(m->cooldown_ms,left)));
    if(left>0){pv->initialized=true;pv->last_at=now;pv->above_at=pv->below_at=-1;pv->stopped=true;pv->stopped_at=now-(ems_param_ms(EP_PV_COOLDOWN)-left);pv->phase=PV_COOLDOWN;pv->wait_ms=(uint32_t)left;}
}

const char *mode_name(control_mode_t m) {
    static const char *names[]={"off","manual","grid_limit","pv"};
    return m>=MODE_OFF && m<=MODE_PV ? names[m] : "off";
}
bool parse_mode(const char *text, control_mode_t *out) {
    if (!text) return false;
    for (int i=MODE_OFF;i<=MODE_PV;i++) if (!strcmp(text,mode_name(i))) { *out=i; return true; }
    return false;
}
bool fresh(int64_t now,int64_t last,int64_t ttl) { return last>0 && now>=last && now-last<=ttl; }
config_gate_t hardware_config_gate(bool charging,bool quiescent,bool has_measurements,
                                  bool meter_fresh,const float actual[3]) {
    if(charging)return CONFIG_GATE_CHARGING;
    if(!quiescent)return CONFIG_GATE_MOVING;
    /* Initial configuration is possible before any meter has been connected.
       This only stores the wiring; it neither switches a contactor nor permits
       charging without feedback. Once measured, require fresh zero current. */
    if(!has_measurements)return CONFIG_GATE_OK;
    if(!meter_fresh)return CONFIG_GATE_STALE;
    if(!actual)return CONFIG_GATE_INVALID;
    for(unsigned p=0;p<3;p++)if(!isfinite(actual[p])||actual[p]<0)return CONFIG_GATE_INVALID;
    for(unsigned p=0;p<3;p++)if(actual[p]>=1)return CONFIG_GATE_CURRENT;
    return CONFIG_GATE_OK;
}
bool hardware_config_change_allowed(bool charging,bool quiescent,bool has_measurements,
                                    bool meter_fresh,const float actual[3]) {
    return hardware_config_gate(charging,quiescent,has_measurements,meter_fresh,actual)==CONFIG_GATE_OK;
}
bool fixed_wiring_change_allowed(unsigned before,unsigned after,bool charging,
                                 bool phase_ready,bool has_measurements,
                                 bool meter_fresh,const float actual[3]) {
    if(after!=1&&after!=3)return false;
    return before==after||hardware_config_change_allowed(charging,phase_ready,has_measurements,meter_fresh,actual);
}
bool phase_option_change_allowed(bool was_enabled,bool requested_enabled,
                                 unsigned active_phases,bool phase_ready,
                                 bool meter_fresh,const float actual[3]) {
    if(was_enabled==requested_enabled) return true;
    if(!meter_fresh || !actual) return false;
    for(unsigned p=0;p<3;p++) if(!range(actual[p],0,0.999f)) return false;
    /* An observed phase-switch fault must not prevent a stopped installation
       from switching the experimental option off. Enabling still requires the
       normal three-phase position and a healthy state machine. */
    return !requested_enabled || (active_phases==3 && phase_ready);
}
bool phase_setup_change_allowed(bool was_enabled,bool requested_enabled,
                                unsigned active_phases,bool phase_ready,bool charging,
                                bool has_measurements,bool meter_fresh,const float actual[3]) {
    if(was_enabled==requested_enabled)return true;
    if(charging)return false;
    /* Preparing a previously disabled contactor on a new installation does
       not authorize switching: the rebooted controller still needs current
       measurements and a confirmed contact position before charging. */
    (void)active_phases;
    /* Store wiring only. The active driver changes after reboot and must
       confirm its position before charging; a setup fault is not a veto. */
    if(requested_enabled)return hardware_config_change_allowed(false,phase_ready,has_measurements,meter_fresh,actual);
    if(!has_measurements)return true;
    return phase_option_change_allowed(was_enabled,false,active_phases,phase_ready,meter_fresh,actual);
}
ems_wifi_mode_t wifi_recovery_mode(bool configured,bool online,bool forced_ap,int64_t now,int64_t lost_at) {
    if(!configured || forced_ap) return EMS_WIFI_AP;
    if(online) return EMS_WIFI_STA;
    if(lost_at>0 && now>=lost_at && now-lost_at>=300000) return EMS_WIFI_AP_STA;
    return EMS_WIFI_STA;
}
float manual_minimum_current_a(const settings_t *s,unsigned phases) {
    float minimum=s->min_charge_a;
    if(phases!=3||fabsf(minimum-EMS_DEFAULT_MIN_CHARGE_A)>=.01f)return minimum;
    float watts_per_amp=ems_phase_voltage_sum(s,3)*s->power_factor;
    return watts_per_amp>0?fmaxf(minimum,EMS_DEFAULT_THREE_PHASE_POWER_KW*1000/watts_per_amp):minimum;
}
float manual_minimum_power_kw(const settings_t *s,unsigned phases) {
    if(!s||(phases!=1&&phases!=3))return NAN;
    float kw=manual_minimum_current_a(s,phases)*ems_phase_voltage_sum(s,phases)*s->power_factor/1000;
    if(!isfinite(kw)||kw<=0)return NAN;
    return ceilf((kw-.000001f)*10)/10;
}
float control_target(const settings_t *s,bool meter_ok,bool feedback_ok,bool pv_ok) {
    if (!s->enabled || s->mode==MODE_OFF || !meter_ok || !feedback_ok) return 0;
    if (s->mode==MODE_PV && !pv_ok) return 0;
    float target=s->mode==MODE_MANUAL ? s->manual_current_a : s->mode==MODE_PV ? s->pv_surplus_a : s->max_charge_a;
    float minimum=s->min_charge_a;
    if (!isfinite(target) || target<minimum) return 0;
    if(s->mode==MODE_MANUAL){
        float manual_floor=manual_minimum_current_a(s,s->charge_phases);
        if(manual_floor>s->max_charge_a)return 0;
        target=fmaxf(target,manual_floor);
    }
    return fminf(target,s->max_charge_a);
}
bool house_phase_currents_ready(bool supported,const float house[3],int64_t now,int64_t measured_at) {
    if(!supported || !house || !fresh(now,measured_at,EMS_HOUSE_TTL)) return false;
    for(int p=0;p<3;p++) if(!range(house[p],0,1000)) return false;
    return true;
}
float grid_guard_target(const settings_t *s,float requested,bool house_ready) {
    if(!isfinite(requested) || requested<=0) return 0;
    if(!s->grid_guard_enabled || house_ready) return requested;
    /* Missing house phase currents remove only the per-phase house protection.
       Keep the normal Wallbox feedback loop, with an 8 kW target ceiling.
       Never increase a smaller request or override another stop condition. */
    float watts_per_amp=ems_phase_voltage_sum(s,s->charge_phases)*s->power_factor;
    if(!isfinite(watts_per_amp) || watts_per_amp<=0) return 0;
    return fminf(requested,fminf(s->max_charge_a,EMS_GRID_FALLBACK_W/watts_per_amp));
}
float charge_plan_maximum_kw(const settings_t *s,bool house_ready,bool evu_active) {
    /* Plans request three phases for their final grid completion. Account for
       all configured ceilings when deciding when that completion must start. */
    float current=s->max_charge_a;
    if(s->evu_input_enabled && evu_active) current=fminf(current,s->evu_limit_a);
    unsigned phases=s->phase_switch_enabled?3:s->fixed_charge_phases;
    float watts=current*ems_phase_voltage_sum(s,phases)*s->power_factor;
    if(s->grid_guard_enabled && !house_ready) watts=fminf(watts,EMS_GRID_FALLBACK_W);
    return isfinite(watts)?fmaxf(0,watts/1000):0;
}
bool phase_feedback_matches(bool required,unsigned observed,unsigned expected) {
    return (expected==1 || expected==3) && (!required || observed==expected);
}
bool phase_motion_complete(bool required,unsigned observed,unsigned expected,int64_t elapsed_ms) {
    return phase_feedback_matches(required,observed,expected) && elapsed_ms>=0 && (required || elapsed_ms>=2000);
}
void wired_backup_report(const settings_t *s,float target,float reported[3]){
    float load=s->grid_limit_a+s->max_charge_a+1;
    if(target==s->max_charge_a&&target>0)load=fmaxf(0,s->grid_limit_a-target);
    for(unsigned i=0;i<3;i++)reported[i]=load;
}

void grid_guard_report(const settings_t *s,bool house_ready,const float house[3],float reported[3]) {
    /* The single-phase Shell input only has L1. Inactive charging phases must
       stay zero even when a three-phase house meter is available. */
    unsigned phases=s->charge_phases==1?1:3;
    for(unsigned p=phases;p<3;p++)reported[p]=0;
    if(!s->grid_guard_enabled || !house_ready) return;
    for(unsigned p=0;p<phases;p++) reported[p]=fmaxf(reported[p],house[p]);
}
bool charge_guard_blocked(const charge_guard_t *g,int64_t now) {
    return g->latched || now<g->retry_until;
}
void charge_guard_step(charge_guard_t *g,bool requested,bool feedback_ok,const float actual[3],float minimum_a,int64_t now) {
    if(g->latched) return;
    if(now<g->last_at) { memset(g,0,sizeof(*g)); g->retry_until=now+ems_param_ms(EP_STOP_RETRY); }
    if(now-g->last_at>EMS_METER_TTL) g->low_since=g->charging_since=0;
    g->last_at=now;
    unsigned keep=0;
    for(unsigned i=0;i<g->stop_count;i++) if(now-g->stops[i]<EMS_CHARGE_STOP_WINDOW_MS) g->stops[keep++]=g->stops[i];
    g->stop_count=keep;
    if(!requested) { g->seen_charging=false; g->low_since=g->charging_since=0; return; }
    if(now<g->retry_until) return;
    if(!feedback_ok) { g->low_since=g->charging_since=0; return; }
    float peak=0;
    for(int p=0;p<3;p++) { if(!range(actual[p],0,999)) { g->low_since=0; return; } peak=fmaxf(peak,actual[p]); }
    /* A brief phantom/starting current must not count as a completed charge.
       Require sustained current near the commissioned minimum first. */
    if(peak>=fmaxf(4,minimum_a-1.5f)) {
        if(!g->charging_since)g->charging_since=now;
        if(now-g->charging_since>=8000)g->seen_charging=true;
    }else g->charging_since=0;
    if(peak>=1 || !g->seen_charging) { g->low_since=0; return; }
    /* Idle without a car never arms the guard. The Shell may briefly pause
       while applying a new DLB value, so only treat a continuous 20 s loss
       of current as a physical stop. Retry after 30 s and latch only after
       five confirmed stops in a rolling 5 min. A 3 min window could never
       contain five stops with the required confirmation and retry times. */
    if(!g->low_since) g->low_since=now;
    if(now-g->low_since<EMS_CHARGE_STOP_CONFIRM_MS) return;
    g->seen_charging=false; g->low_since=g->charging_since=0;
    g->stops[g->stop_count++]=now;
    g->latched=g->stop_count>=(unsigned)ems_param(EP_STOP_COUNT); g->retry_until=now+ems_param_ms(EP_STOP_RETRY);
}
void control_report(const settings_t *s,const float actual[3],float target,float house_power_w,bool house_power_ok,float out[3]) {
    for (int p=0;p<3;p++) {
        if(s->charge_phases==1 && p>0){out[p]=0;continue;}
        /* Shell DLB asks for grid-connection current. Manual/grid-limit control
           must include the measured Wallbox current in the feedback equation;
           feeding the house meter into that path makes an 8 A target unstable. */
        bool feedback=range(actual[p],0,999);
        float minimum=s->min_charge_a;
        float desired=range(target,minimum,s->max_charge_a)?target:0;
        /* The target is the measured vehicle current. The Shell/Xemex path
           settles above its DLB request, so compensate that measured offset.
           The protocol floor remains 6 A; the commissioned 8 A floor applies
           to the measured target and must not suppress this compensation. */
        if(desired>0)desired=fmaxf(EMS_MIN_CHARGE_A,desired-s->current_offset_a);
        /* A stop must remove the entire configured charging headroom, including
           while the car is still drawing current. A 1 A overload is only a
           small reduction request, not an unambiguous zero-headroom request.
           Keep this asserted at zero measured current to prevent restarting.
           Delivery and physical stop still depend on the Shell DLB link. */
        float requested_grid=s->grid_limit_a+s->max_charge_a+1.0f;
        if(desired>0 && feedback) {
            float error=desired-actual[s->charge_phases==1?0:p];
            /* Correct the full current error in both directions. Halving the
               downward error left a persistent measured offset near 8 A. */
            requested_grid=s->grid_limit_a-error;
            if(fabsf(error)<0.25f) requested_grid=s->grid_limit_a;
        }
        float outside=NAN;
        if(s->mode==MODE_PV && house_power_ok && isfinite(house_power_w))
            outside=house_power_w/(ems_phase_voltage_sum(s,s->charge_phases)*s->power_factor)-(feedback?actual[s->charge_phases==1?0:p]:0);
        /* Without a fresh house value, retain a deliberately conservative fallback.
           It never pretends that wallbox current is external household load. */
        if(!isfinite(outside)) outside=requested_grid;
        out[p]=fmaxf(0,fmaxf(requested_grid,outside));
    }
}
uint16_t modbus_crc(const uint8_t *d,size_t n) {
    uint16_t crc=0xffff;
    for(size_t i=0;i<n;i++) { crc^=d[i]; for(int j=0;j<8;j++) crc=(crc&1)?(crc>>1)^0xa001:crc>>1; }
    return crc;
}
void append_crc(uint8_t *d,size_t n) { uint16_t c=modbus_crc(d,n); d[n]=c; d[n+1]=c>>8; }
bool valid_frame(const uint8_t *d,size_t n) { return n>=4 && modbus_crc(d,n)==0; }
static float get_float(const uint8_t *d) {
    uint32_t raw=((uint32_t)d[0]<<24)|((uint32_t)d[1]<<16)|((uint32_t)d[2]<<8)|d[3];
    float f; memcpy(&f,&raw,4); return f;
}
bool decode_meter(const uint8_t *d,size_t n,uint8_t address,float out[3]) {
    if(n!=17 || !valid_frame(d,n) || d[0]!=address || d[1]!=3 || d[2]!=12) return false;
    float values[3];
    for(int p=0;p<3;p++) { values[p]=get_float(d+3+p*4); if(!range(values[p],0,999)) return false; }
    memcpy(out,values,sizeof(values)); return true;
}
bool decode_sdm(const uint8_t *d,size_t n,uint8_t address,float *out,unsigned count,float lo,float hi) {
    if(!count || count>3 || n!=5+count*4 || !valid_frame(d,n) || d[0]!=address || d[1]!=4 || d[2]!=count*4) return false;
    float values[3];
    for(unsigned p=0;p<count;p++) { values[p]=get_float(d+3+p*4); if(!range(values[p],lo,hi)) return false; }
    memcpy(out,values,count*sizeof(float)); return true;
}
const sdm_profile_t *sdm_profile(const char *type) {
    static const sdm_profile_t sdm230={0x0006,0x000c,1},sdm630={0x0006,0x0034,3};
    if(!strcmp(type,"sdm230") || !strcmp(type,"sdm120")) return &sdm230;
    if(!strcmp(type,"sdm630") || !strcmp(type,"sdm630mct")) return &sdm630;
    return NULL;
}
bool decode_sdm_reading(const sdm_profile_t *profile,uint8_t address,
    const uint8_t *currents,size_t current_length,const uint8_t *power,size_t power_length,
    float out[3],float *total_w) {
    if(!profile || (profile->phases!=1 && profile->phases!=3)) return false;
    float measured[3]={0},watts;
    if(!decode_sdm(currents,current_length,address,measured,profile->phases,0,999) ||
       !decode_sdm(power,power_length,address,&watts,1,0,333333)) return false;
    /* SDM230 measures one phase of this user's balanced three-phase Wallbox.
       Only the phase current is copied; the total active power is multiplied. */
    if(profile->phases==1) { measured[1]=measured[2]=measured[0]; watts*=3; }
    memcpy(out,measured,sizeof(measured)); *total_w=watts; return true;
}
static bool reg_value(uint16_t reg,const settings_t *s,const float currents[3],uint16_t *out) {
    if(reg>=0x4000 && reg<=0x400f) {
        const uint16_t info[]={0,1,20802,s->wallbox_address,9600,0x3f80,0,0x4000,0,0x3f80,0,80,2000,0x24,1,0};
        *out=info[reg-0x4000]; return true;
    }
    if(reg<0x500c || reg>0x5011) return false;
    uint32_t raw; memcpy(&raw,&currents[(reg-0x500c)/2],4);
    *out=(reg&1)?raw&0xffff:raw>>16; return true;
}
size_t modbus_reply(const uint8_t *req,size_t n,uint8_t *out,const settings_t *s,const float currents[3]) {
    if(n!=8 || !valid_frame(req,n) || req[0]!=s->wallbox_address) return 0;
    uint8_t error=0; uint16_t start=(req[2]<<8)|req[3],count=(req[4]<<8)|req[5];
    if(req[1]!=3 && req[1]!=4) error=1;
    else if(!count || count>125) error=3;
    else if((uint32_t)start+count>0x10000) error=2;
    out[0]=req[0]; out[1]=req[1]; out[2]=(uint8_t)(count*2);
    if(!error) for(uint16_t i=0;i<count;i++) {
        uint16_t value;
        if(!reg_value(start+i,s,currents,&value)) { error=2; break; }
        out[3+i*2]=value>>8; out[4+i*2]=value;
    }
    size_t len=error?3:3+count*2;
    if(error) { out[1]|=0x80; out[2]=error; }
    append_crc(out,len); return len+2;
}
static energy_day_t *day_bucket(energy_store_t *s,uint32_t date) {
    int oldest=0;
    for(int i=0;i<EMS_DAYS;i++) {
        if(s->days[i].date==date) return &s->days[i];
        if(s->days[i].date<s->days[oldest].date) oldest=i;
    }
    if(s->days[oldest].date>date) return NULL;
    memset(&s->days[oldest],0,sizeof(s->days[oldest])); s->days[oldest].date=date;
    return &s->days[oldest];
}
static void add_day(energy_store_t *s,uint32_t date,int source,double wh,int64_t ms,bool charging) {
    energy_day_t *day=date?day_bucket(s,date):NULL;
    if(day) { day->wh[source]+=wh; day->covered_ms[source]+=ms; if(source==0 && charging) day->charging_ms+=ms; }
    else s->undated_wh[source]+=wh;
}
void energy_step(energy_t *e,int64_t now,int64_t epoch,uint32_t date,int64_t midnight,
                 const double power[2],const int64_t expires[2]) {
    e->days_pruned=false;
    if(date && date!=e->last_date){
        if(e->last_date)e->days_pruned=true; /* Checkpoint the completed day promptly. */
        uint32_t first=history_first_date(date);
        for(unsigned d=0;d<EMS_DAYS;d++){
            if(e->store.days[d].date && e->store.days[d].date<first){
                e->store.days[d]=(energy_day_t){0};e->days_pruned=true;
            }
        }
    }
    if(e->started && now>e->last_ms && now-e->last_ms<=5000) {
        int64_t dt=now-e->last_ms;
        bool clock_ok=date && e->last_date && llabs((epoch-e->last_epoch_ms)-dt)<=2000;
        for(int s=0;s<2;s++) {
            int64_t end=now<e->expires[s]?now:e->expires[s];
            int64_t ms=end-e->last_ms;
            if(ms<=0 || !range(e->previous_w[s],0,1000000)) continue;
            double wh=s==0&&e->primary_metered?0:e->previous_w[s]*ms/3600000.0;
            e->store.total_wh[s]+=wh; e->boot_wh[s]+=wh;
            if(clock_ok && date!=e->last_date) {
                int64_t before=midnight-e->last_epoch_ms;
                if(before<0) before=0;
                if(before>ms) before=ms;
                add_day(&e->store,e->last_date,s,wh*before/ms,before,e->previous_w[s]>=1000);
                add_day(&e->store,date,s,wh*(ms-before)/ms,ms-before,e->previous_w[s]>=1000);
            } else add_day(&e->store,clock_ok?date:0,s,wh,ms,e->previous_w[s]>=1000);
            /* Split intervals at minute boundaries for a real average, including gaps. */
            for(int64_t t=e->last_ms;t<end;) {
                int64_t minute=t/60000, until=(minute+1)*60000;
                if(until>end) until=end;
                energy_point_t *point=&e->history[minute%EMS_HISTORY];
                if(point->minute!=minute) { memset(point,0,sizeof(*point)); point->minute=minute; }
                point->wh[s]+=wh*(until-t)/ms;
                point->covered_ms[s]+=(uint32_t)(until-t); t=until;
            }
        }
    }
    e->store.version=2; e->started=true; e->last_ms=now; e->last_epoch_ms=epoch; e->last_date=date;
    for(int s=0;s<2;s++) {
        e->previous_w[s]=power[s];
        e->expires[s]=range(power[s],0,1000000)?expires[s]:0;
    }
}
static uint32_t previous_energy_date(uint32_t date){
    unsigned y=date/10000,m=date/100%100,d=date%100;
    if(d>1)return date-1;
    if(m==1){y--;m=12;}else m--;
    const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return y*10000+m*100+days[m-1]+(m==2&&y%4==0&&(y%100!=0||y%400==0));
}
void energy_add_metered(energy_t *e,int64_t from_ms,int64_t to_ms,int64_t from_epoch,int64_t to_epoch,uint32_t date,int64_t midnight,double wh){
    if(!e||!isfinite(wh)||wh<=0||wh>1000000)return;
    e->store.total_wh[0]+=wh;e->boot_wh[0]+=wh;
    int64_t duration=to_epoch-from_epoch;
    bool timed=date&&from_epoch>0&&duration>0&&llabs(duration-(to_ms-from_ms))<=2000;
    if(!timed)add_day(&e->store,0,0,wh,0,false);
    else if(from_epoch>=midnight)add_day(&e->store,date,0,wh,0,false);
    else {
        double before=fmin(1,fmax(0,(double)(midnight-from_epoch)/duration));
        add_day(&e->store,duration<=86400000?previous_energy_date(date):0,0,wh*before,0,false);
        add_day(&e->store,date,0,wh*(1-before),0,false);
    }
    int64_t span=to_ms-from_ms;
    if(span<=0)return;
    int64_t start=from_ms>0?from_ms:0;
    if(start<to_ms-(EMS_HISTORY-1)*60000)start=to_ms-(EMS_HISTORY-1)*60000;
    for(int64_t t=start;t<to_ms;){
        int64_t minute=t/60000,until=(minute+1)*60000;if(until>to_ms)until=to_ms;
        energy_point_t *point=&e->history[minute%EMS_HISTORY];
        if(point->minute!=minute){memset(point,0,sizeof(*point));point->minute=minute;}
        point->wh[0]+=wh*(until-t)/span;t=until;
    }
}
bool energy_store_valid(const energy_store_t *s) {
    if(s->version!=2) return false;
    for(int p=0;p<2;p++) {
        if(!range(s->total_wh[p],0,1e15) || !range(s->undated_wh[p],0,s->total_wh[p]+0.01)) return false;
        for(int d=0;d<EMS_DAYS;d++)
            if(!range(s->days[d].wh[p],0,s->total_wh[p]+0.01) || s->days[d].covered_ms[p]>172800000) return false;
    }
    for(int d=0;d<EMS_DAYS;d++) if(s->days[d].charging_ms>s->days[d].covered_ms[0]) return false;
    return true;
}
void manual_report_smooth_mode(manual_report_filter_t *filter,const settings_t *s,float target,int64_t now,float report[3],bool as_manual) {
    if(s->charge_phases==1) {
        report[1]=report[2]=0;
        filter->reported[1]=filter->reported[2]=0;
    }
    /* The same one-phase actuator must use the same feedback timing in PV
       and manual operation. The former bypass in PV made the compensated
       minimum undershoot; removing compensation instead left an overshoot. */
    if((!as_manual && s->mode!=MODE_MANUAL && !(s->mode==MODE_PV && s->charge_phases==1))||target<=0||!isfinite(target)) { filter->active=false; return; }
    unsigned phases=s->charge_phases==1?1:3;
    /* A stop or invalid feedback must bypass the ramp on every active phase. */
    for(unsigned p=0;p<phases;p++) {
        if(!isfinite(report[p]) || report[p]>=s->grid_limit_a+s->max_charge_a+1.0f) {
            filter->active=false;return;
        }
    }
    bool seed=!filter->active||now<=filter->last_ms||now-filter->last_ms>5000;
    for(unsigned p=0;p<phases;p++) {
        /* Preserve the commissioned three-phase start permission: grant
           headroom while the car is idle, then regulate from measured current.
           One-phase operation retains its independently proven neutral seed. */
        if(seed) {
            filter->reported[p]=phases==1?fmaxf(s->grid_limit_a,report[p]):report[p];
            report[p]=filter->reported[p];continue;
        }
        /* Once fresh feedback reaches the requested current, revoke all
           remaining increase immediately. A start-up value below the grid
           limit is obsolete here and would keep the Shell accelerating. */
        if(phases==3 && report[p]>=s->grid_limit_a)
            filter->reported[p]=fmaxf(s->grid_limit_a,filter->reported[p]);
        float delta=report[p]-filter->reported[p];
        /* Release obsolete overload immediately as measured current falls.
           Holding it would keep reducing the Shell limit below the car's
           minimum, stopping and restarting the charge. */
        if(delta<0 && filter->reported[p]>s->grid_limit_a) {
            filter->reported[p]=fmaxf(s->grid_limit_a,report[p]);
        } else {
            /* Keep the commissioned one-/three-phase gains. The essential
               correction is revoking obsolete start permission above, so the
               gentle ramp starts at the grid limit instead of many amps below. */
            float error=report[p]-s->grid_limit_a;
            float rate;
            if(phases==1)rate=delta<0?0.3f:error>2.0f?0.5f:0.15f;
            else {
                rate=target<=8.8f?0.05f:target<9?0.15f:target<13?0.4f:0.2f;
                if(delta<0)rate*=2;
            }
            /* Keep the commissioned offset compensation continuously active.
               In the experimental low range, approach quickly from far away
               but use smaller steps within 1 A of the measured target. */
            bool low_floor=phases==3&&target<=s->min_charge_a+1.0f;
            if(low_floor&&delta>0)
                rate=report[p]-s->grid_limit_a-s->current_offset_a>1.0f?.3f:.02f;
            float max_delta=rate*(now-filter->last_ms)/1000.0f;
            if(low_floor&&delta>0)max_delta=fminf(max_delta,rate>.1f?.5f:.04f);
            filter->reported[p]+=fminf(max_delta,fmaxf(-max_delta,delta));
        }
        report[p]=filter->reported[p];
    }
    filter->last_ms=now;filter->active=true;
}
void manual_report_smooth(manual_report_filter_t *filter,const settings_t *s,float target,int64_t now,float report[3]) {
    manual_report_smooth_mode(filter,s,target,now,report,false);
}
typedef struct {
    uint32_t date;
    double wh[EMS_SOURCES];
    uint64_t covered_ms[EMS_SOURCES];
} energy_day_v1_t;
bool energy_store_visit(const void *blob,size_t length,energy_store_t *out,
                        energy_day_visitor_t visitor,void *context) {
    size_t header=offsetof(energy_store_t,days);
    if(!blob||!out||length<header)return false;
    energy_store_t decoded={0};
    memcpy(&decoded,blob,header);
    if(decoded.version!=1 && decoded.version!=2)return false;
    size_t stride=decoded.version==1?sizeof(energy_day_v1_t):sizeof(energy_day_t);
    size_t count=(length-header)/stride;
    if((count!=EMS_DAYS&&count!=EMS_LEGACY_SHORT_DAYS&&count!=EMS_LEGACY_DAYS)||length!=header+count*stride)return false;
    decoded.version=2;
    for(unsigned i=0;i<count;i++){
        energy_day_t day={0};
        memcpy(&day,(const char *)blob+header+i*stride,stride);
        if(!day.date)continue;
        if(!history_date_valid(day.date)||day.charging_ms>day.covered_ms[0])return false;
        for(unsigned s=0;s<EMS_SOURCES;s++)
            if(!range(day.wh[s],0,decoded.total_wh[s]+0.01)||day.covered_ms[s]>172800000)return false;
        energy_day_t *dst=day_bucket(&decoded,day.date);
        if(dst)*dst=day;
    }
    if(!energy_store_valid(&decoded)) return false;
    if(visitor){
        uint32_t latest=0;
        for(unsigned i=0;i<EMS_DAYS;i++)if(decoded.days[i].date>latest)latest=decoded.days[i].date;
        uint32_t first=history_first_date(latest);
        for(unsigned i=0;i<count;i++){
            energy_day_t day={0};
            memcpy(&day,(const char *)blob+header+i*stride,stride);
            if(day.date&&day.date>=first&&!visitor(&day,context))return false;
        }
    }
    *out=decoded; return true;
}
bool energy_store_decode(const void *blob,size_t length,energy_store_t *out){
    return energy_store_visit(blob,length,out,NULL,NULL);
}
