/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef Y900_IPE_3A_LIB_H
#define Y900_IPE_3A_LIB_H
#include "ipe_provider.h"
void y900_ipe_a3_select(const char *sensor);
void y900_ipe_a3_pre_streamon(int vfe_fd);
int y900_ipe_a3_focus_seed(const char *sensor, int hw_min, int hw_max,
                           int *out_inf, int *out_macro);
void y900_ipe_a3_apply_telemetry(const struct ipe_a3_telemetry *t, int vfe_fd);
const struct ipe_a3_ops *y900_ipe_a3_ops(void);

/* Calibrated single-gamma AE target on 14-bit (16383) scale (~18.8% linear
 * gray before IFE980 GLUT160 lift/contrast).  Double-gamma Mode0/linear-off
 * keeps the legacy 2200.0 underexposure target. */
#define IPE_3A_SINGLE_GAMMA_Y_TARGET 3075.0

struct ipe_still_exp_saved {
    int valid;
    int vb_saved;
    int cur_vb;
    int cur_exp;
    int cur_gain;
    int cur_exp_max;
    double cur_gain_x;
    double cur_exp_ms;
    double still_gain_x;
    double still_exp_ms;
};

int y900_ipe_a3_prepare_still_exposure(int sensor_fd, int vfe_fd,
                                       const struct ipe_a3_telemetry *preview_tel,
                                       struct ipe_still_exp_saved *saved,
                                       struct ipe_a3_telemetry *still_tel);
void y900_ipe_a3_restore_preview_exposure(int sensor_fd,
                                          const struct ipe_still_exp_saved *saved);

double ipe_3a_select_y_target(int dyn_iq, int linear_gamma152,
                              int has_explicit, double explicit_target);
double ipe_3a_resolve_y_target_env(void);
void ipe_3a_set_default_dyn_iq(int enabled);
#endif
