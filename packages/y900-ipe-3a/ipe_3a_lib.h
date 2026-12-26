/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef Y900_IPE_3A_LIB_H
#define Y900_IPE_3A_LIB_H
#include "ipe_provider.h"
void y900_ipe_a3_select(const char *sensor);
void y900_ipe_a3_apply_telemetry(const struct ipe_a3_telemetry *t, int vfe_fd);
const struct ipe_a3_ops *y900_ipe_a3_ops(void);
#endif
