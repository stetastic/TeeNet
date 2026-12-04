/* Ease the three-phase reduction near a 6 kW target.
   The normal regulator supplies the current report for each Modbus request. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

typedef struct {
    float previous_target, anchor, cap_above_neutral;
    int64_t last_request, last_sample, anchor_at, step_at, cap_until;
} six_kw_brake_t;

static inline void six_kw_brake(six_kw_brake_t *s, bool allowed, bool six_kw,
                                int64_t now, int64_t sample_at, float target,
                                float neutral, const float amps[3], float report[3]) {
    if (!allowed || !isfinite(target) || !isfinite(neutral) || target <= 0 ||
        sample_at <= 0 || sample_at > now || now-sample_at > 2500) {
        *s = (six_kw_brake_t){0};
        return;
    }
    float hi=amps[0], lo=amps[0];
    for (unsigned p=0; p<3; ++p) {
        if (!isfinite(amps[p]) || amps[p]<1 || !isfinite(report[p])) {
            *s = (six_kw_brake_t){0};
            return;
        }
        hi=fmaxf(hi,amps[p]); lo=fminf(lo,amps[p]);
    }
    if (hi-lo>0.8f || now<=s->last_request || now-s->last_request>4500 ||
        sample_at<s->last_sample) {
        *s=(six_kw_brake_t){0};
    }
    if (hi-lo>0.8f) return;
    if (six_kw && s->previous_target>=target+2.0f && lo>=target+2.0f) {
        s->step_at=now;
        s->anchor=hi; s->anchor_at=sample_at; s->cap_until=0;
    } else if (!six_kw || fabsf(target-s->previous_target)>0.05f ||
               (s->step_at && now-s->step_at>90000) || lo<=target+0.20f) {
        s->step_at=0; s->cap_until=0;
    }
    s->previous_target=target; s->last_request=now;
    if (!s->step_at) {s->last_sample=sample_at; return;}

    if (sample_at>s->last_sample) {
        float drop=s->anchor-hi, error=hi-target;
        int64_t elapsed=sample_at-s->anchor_at;
        if (drop>=0.25f && elapsed>=1000 && elapsed<=9000) {
            /* Only a witnessed descending step can arm the prediction. The
               correction is bounded to 0.6 A relative to the normal report.
               A stationary meter sample never extends the deadline. */
            float slope=fminf(drop*1000.0f/elapsed,0.6f);
            if (error>0.2f && error<=2.5f && error<=0.4f+5.0f*slope) {
                s->cap_above_neutral=fmaxf(0.0f,error-0.6f);
                s->cap_until=sample_at+5500;
            }
        }
        if (fabsf(drop)>=0.25f || elapsed>9000) {
            if (drop < -0.25f) s->cap_until=0;
            s->anchor_at=sample_at; s->anchor=hi;
        }
        s->last_sample=sample_at;
    }
    if (now>=s->cap_until) return;
    for (unsigned p=0;p<3;++p) {
        /* Never go below the commissioned neutral or change an increase;
           never release more than 0.6 A of the baseline reduction. */
        float cap=fmaxf(neutral+s->cap_above_neutral,report[p]-0.6f);
        report[p]=fminf(report[p],cap);
    }
}
