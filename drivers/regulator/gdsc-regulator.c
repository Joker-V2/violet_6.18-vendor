// SPDX-License-Identifier: GPL-2.0-only
/*
 * GDSCs are generic power domains on this kernel, while the downstream
 * Qualcomm drivers (camera) switch them as regulators. Each node of this
 * driver is a regulator that keeps its power domain on while it is enabled.
 * REGULATOR_MODE_FAST hands the domain over to hardware control.
 *
 * The clock controllers here do not scale CX with their clock rates, so a
 * node may name a second power domain, "cx", held at qcom,cx-level while
 * the regulator is enabled.
 */

#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>

struct gdsc_regulator {
	struct regulator_desc desc;
	struct device *dev;
	struct device *cx_dev;
	u32 cx_level;
	bool enabled;
};

static int gdsc_regulator_enable(struct regulator_dev *rdev)
{
	struct gdsc_regulator *gr = rdev_get_drvdata(rdev);
	int ret;

	ret = pm_runtime_resume_and_get(gr->dev);
	if (ret)
		return ret;

	if (gr->cx_dev) {
		ret = dev_pm_genpd_set_performance_state(gr->cx_dev,
							 gr->cx_level);
		if (ret) {
			pm_runtime_put_sync(gr->dev);
			return ret;
		}
	}

	gr->enabled = true;
	return 0;
}

static int gdsc_regulator_disable(struct regulator_dev *rdev)
{
	struct gdsc_regulator *gr = rdev_get_drvdata(rdev);
	int ret;

	if (gr->cx_dev)
		dev_pm_genpd_set_performance_state(gr->cx_dev, 0);

	ret = pm_runtime_put_sync(gr->dev);
	if (ret < 0)
		return ret;

	gr->enabled = false;
	return 0;
}

static int gdsc_regulator_is_enabled(struct regulator_dev *rdev)
{
	struct gdsc_regulator *gr = rdev_get_drvdata(rdev);

	return gr->enabled;
}

static int gdsc_regulator_set_mode(struct regulator_dev *rdev,
				  unsigned int mode)
{
	struct gdsc_regulator *gr = rdev_get_drvdata(rdev);

	switch (mode) {
	case REGULATOR_MODE_FAST:
		return dev_pm_genpd_set_hwmode(gr->dev, true);
	case REGULATOR_MODE_NORMAL:
		return dev_pm_genpd_set_hwmode(gr->dev, false);
	default:
		return -EINVAL;
	}
}

static unsigned int gdsc_regulator_get_mode(struct regulator_dev *rdev)
{
	struct gdsc_regulator *gr = rdev_get_drvdata(rdev);

	return dev_pm_genpd_get_hwmode(gr->dev) ? REGULATOR_MODE_FAST :
						   REGULATOR_MODE_NORMAL;
}

static const struct regulator_ops gdsc_regulator_ops = {
	.enable = gdsc_regulator_enable,
	.disable = gdsc_regulator_disable,
	.is_enabled = gdsc_regulator_is_enabled,
	.set_mode = gdsc_regulator_set_mode,
	.get_mode = gdsc_regulator_get_mode,
};

static int gdsc_regulator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct regulator_config cfg = {};
	struct regulator_init_data *init;
	struct regulator_dev *rdev;
	struct gdsc_regulator *gr;
	int ret;

	gr = devm_kzalloc(dev, sizeof(*gr), GFP_KERNEL);
	if (!gr)
		return -ENOMEM;

	if (of_property_present(dev->of_node, "power-domain-names")) {
		static const char * const pd_names[] = { "gdsc", "cx" };
		struct dev_pm_domain_attach_data pd_data = {
			.pd_names = pd_names,
			.num_pd_names = ARRAY_SIZE(pd_names),
			.pd_flags = PD_FLAG_DEV_LINK_ON,
		};
		struct dev_pm_domain_list *pd_list;

		ret = devm_pm_domain_attach_list(dev, &pd_data, &pd_list);
		if (ret < 0)
			return dev_err_probe(dev, ret, "power domains\n");
		gr->cx_dev = pd_list->pd_devs[1];
		of_property_read_u32(dev->of_node, "qcom,cx-level",
				     &gr->cx_level);
	} else if (!dev->pm_domain) {
		return dev_err_probe(dev, -ENODEV, "no power domain\n");
	}

	init = of_get_regulator_init_data(dev, dev->of_node, &gr->desc);
	if (!init)
		return -ENOMEM;

	init->constraints.valid_ops_mask |= REGULATOR_CHANGE_STATUS |
					    REGULATOR_CHANGE_MODE;
	init->constraints.valid_modes_mask |= REGULATOR_MODE_NORMAL |
					      REGULATOR_MODE_FAST;

	gr->dev = dev;
	gr->desc.name = init->constraints.name ?: dev_name(dev);
	gr->desc.type = REGULATOR_VOLTAGE;
	gr->desc.owner = THIS_MODULE;
	gr->desc.ops = &gdsc_regulator_ops;

	ret = devm_pm_runtime_enable(dev);
	if (ret)
		return ret;

	cfg.dev = dev;
	cfg.init_data = init;
	cfg.driver_data = gr;
	cfg.of_node = dev->of_node;

	rdev = devm_regulator_register(dev, &gr->desc, &cfg);
	if (IS_ERR(rdev))
		return dev_err_probe(dev, PTR_ERR(rdev), "register failed\n");

	return 0;
}

static const struct of_device_id gdsc_regulator_match[] = {
	{ .compatible = "qcom,gdsc-regulator" },
	{ }
};
MODULE_DEVICE_TABLE(of, gdsc_regulator_match);

static struct platform_driver gdsc_regulator_driver = {
	.probe = gdsc_regulator_probe,
	.driver = {
		.name = "gdsc-regulator",
		.of_match_table = gdsc_regulator_match,
	},
};
module_platform_driver(gdsc_regulator_driver);

MODULE_DESCRIPTION("GDSC power domains as regulators");
MODULE_LICENSE("GPL");
