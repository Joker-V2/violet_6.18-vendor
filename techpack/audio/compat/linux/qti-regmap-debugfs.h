/* SPDX-License-Identifier: GPL-2.0-only */
/* The regmap core's own debugfs covers codec registers */
#ifndef __COMPAT_QTI_REGMAP_DEBUGFS_H
#define __COMPAT_QTI_REGMAP_DEBUGFS_H
struct device;
struct regmap;

static inline int devm_regmap_qti_debugfs_register(struct device *dev,
						   struct regmap *regmap)
{
	return 0;
}
#endif
