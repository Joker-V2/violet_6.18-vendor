// SPDX-License-Identifier: GPL-2.0-only
/*
 * Downstream subsystem notifications for IPA, passed on from the
 * remoteproc SSR notifier of the subsystem.
 */

#include <linux/err.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <soc/qcom/subsystem_notif.h>

struct subsys_notif_compat {
	struct notifier_block nb;
	struct notifier_block *client;
	void *ssr;
};

static int subsys_notif_compat_call(struct notifier_block *nb,
				    unsigned long code, void *data)
{
	struct subsys_notif_compat *c =
		container_of(nb, struct subsys_notif_compat, nb);
	struct qcom_ssr_notify_data *ssr = data;
	struct notif_data notif = {
		.crashed = ssr && ssr->crashed,
	};

	return c->client->notifier_call(c->client, code, &notif);
}

void *subsys_notif_register_notifier(const char *subsys_name,
				     struct notifier_block *nb)
{
	struct subsys_notif_compat *c;
	const char *name;

	/* Downstream calls the modem "modem", remoteproc "mpss" */
	if (!strcmp(subsys_name, "modem"))
		name = "mpss";
	else
		return ERR_PTR(-ENODEV);

	c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (!c)
		return ERR_PTR(-ENOMEM);

	c->nb.notifier_call = subsys_notif_compat_call;
	c->client = nb;
	c->ssr = qcom_register_ssr_notifier(name, &c->nb);
	if (IS_ERR(c->ssr)) {
		void *err = c->ssr;

		kfree(c);
		return err;
	}

	return c;
}

int subsys_notif_unregister_notifier(void *subsys_handle,
				     struct notifier_block *nb)
{
	struct subsys_notif_compat *c = subsys_handle;

	if (IS_ERR_OR_NULL(c))
		return -EINVAL;

	qcom_unregister_ssr_notifier(c->ssr, &c->nb);
	kfree(c);
	return 0;
}
