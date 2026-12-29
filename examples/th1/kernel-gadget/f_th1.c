// SPDX-License-Identifier: GPL-2.0-only
/*
 * f_th1 - TH-1 thermo-hygrometer as a kernel USB function.
 *
 * Same descriptors and protocol as device-ffs/th1_ffs.c.  The instance has two
 * configfs attributes, "temp" and "hum" (hundredths), to inject measurements:
 *
 *   mkdir /sys/kernel/config/usb_gadget/G/functions/th1.0
 *   echo -1234 > .../functions/th1.0/temp
 *
 * A single usb_request exists.  @busy is true from usb_ep_queue() to its
 * completion, so the delayed work can never queue it twice.
 */
#include <linux/configfs.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/usb/composite.h>
#include <linux/workqueue.h>

#include "../libusb/th1_proto.h"

#define FW_MAJOR 3
#define FW_MINOR 0

struct f_th1_opts {
	struct usb_function_instance fi;
	s16 temp;		/* 0.01 degree Celsius */
	u16 hum;		/* 0.01 % */
};

struct f_th1 {
	struct usb_function func;
	struct f_th1_opts *opts;
	struct usb_ep *ep;
	struct usb_request *req;
	struct delayed_work work;

	spinlock_t lock;	/* protects everything below */
	unsigned int period_ms;
	bool online, busy, led;
	u8 seq;
};

static inline struct f_th1 *to_f_th1(struct usb_function *f)
{
	return container_of(f, struct f_th1, func);
}

/* ---------- descriptors ------------------------------------------------ */

static struct usb_interface_descriptor th1_intf = {
	.bLength = sizeof(th1_intf),
	.bDescriptorType = USB_DT_INTERFACE,
	/* .bInterfaceNumber and .iInterface: set in bind() */
	.bNumEndpoints = 1,
	.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
};

static struct usb_endpoint_descriptor th1_fs_ep = {
	.bLength = USB_DT_ENDPOINT_SIZE,
	.bDescriptorType = USB_DT_ENDPOINT,
	.bEndpointAddress = USB_DIR_IN,		/* number: usb_ep_autoconfig() */
	.bmAttributes = USB_ENDPOINT_XFER_INT,
	.wMaxPacketSize = cpu_to_le16(sizeof(struct th1_report)),
	.bInterval = 8,				/* 8 ms */
};

static struct usb_endpoint_descriptor th1_hs_ep = {
	.bLength = USB_DT_ENDPOINT_SIZE,
	.bDescriptorType = USB_DT_ENDPOINT,
	.bmAttributes = USB_ENDPOINT_XFER_INT,
	.wMaxPacketSize = cpu_to_le16(sizeof(struct th1_report)),
	.bInterval = 7,				/* 2^(7-1) * 125 us = 8 ms */
};

static struct usb_ss_ep_comp_descriptor th1_ss_comp = {
	.bLength = USB_DT_SS_EP_COMP_SIZE,
	.bDescriptorType = USB_DT_SS_ENDPOINT_COMP,
	.wBytesPerInterval = cpu_to_le16(sizeof(struct th1_report)),
};

static struct usb_descriptor_header *th1_fs_descs[] = {
	(struct usb_descriptor_header *)&th1_intf,
	(struct usb_descriptor_header *)&th1_fs_ep,
	NULL
};

static struct usb_descriptor_header *th1_hs_descs[] = {
	(struct usb_descriptor_header *)&th1_intf,
	(struct usb_descriptor_header *)&th1_hs_ep,
	NULL
};

static struct usb_descriptor_header *th1_ss_descs[] = {
	(struct usb_descriptor_header *)&th1_intf,
	(struct usb_descriptor_header *)&th1_hs_ep,
	(struct usb_descriptor_header *)&th1_ss_comp,
	NULL
};

static struct usb_string th1_string_defs[] = {
	{ .s = "TH-1 sensor" },
	{ }
};

static struct usb_gadget_strings th1_stringtab = {
	.language = 0x0409,
	.strings = th1_string_defs,
};

static struct usb_gadget_strings *th1_strings[] = { &th1_stringtab, NULL };

/* ---------- interrupt endpoint ------------------------------------------ */

static void th1_work(struct work_struct *w)
{
	struct f_th1 *t = container_of(w, struct f_th1, work.work);
	struct th1_report *r = t->req->buf;
	unsigned long flags;
	int ret;

	spin_lock_irqsave(&t->lock, flags);
	if (!t->online || t->busy) {
		spin_unlock_irqrestore(&t->lock, flags);
		return;
	}
	t->busy = true;
	r->sync = TH1_SYNC;
	r->seq = t->seq++;
	r->temp = cpu_to_le16(READ_ONCE(t->opts->temp));
	r->hum = cpu_to_le16(READ_ONCE(t->opts->hum));
	r->flags = t->led ? TH1_FLAG_LED : 0;
	r->csum = th1_csum(r);
	spin_unlock_irqrestore(&t->lock, flags);

	t->req->length = sizeof(*r);
	ret = usb_ep_queue(t->ep, t->req, GFP_KERNEL);
	if (ret) {		/* -ESHUTDOWN: disabled in the meantime */
		spin_lock_irqsave(&t->lock, flags);
		t->busy = false;
		if (t->online)
			schedule_delayed_work(&t->work, msecs_to_jiffies(t->period_ms));
		spin_unlock_irqrestore(&t->lock, flags);
	}
}

static void th1_complete(struct usb_ep *ep, struct usb_request *req)
{
	struct f_th1 *t = req->context;
	unsigned long flags;

	spin_lock_irqsave(&t->lock, flags);
	t->busy = false;
	if (t->online)
		schedule_delayed_work(&t->work, msecs_to_jiffies(t->period_ms));
	spin_unlock_irqrestore(&t->lock, flags);
}

/* ---------- usb_function operations ------------------------------------- */

static int th1_bind(struct usb_configuration *c, struct usb_function *f)
{
	struct usb_composite_dev *cdev = c->cdev;
	struct f_th1 *t = to_f_th1(f);
	struct usb_string *us;
	int ret;

	us = usb_gstrings_attach(cdev, th1_strings, ARRAY_SIZE(th1_string_defs));
	if (IS_ERR(us))
		return PTR_ERR(us);
	th1_intf.iInterface = us[0].id;

	ret = usb_interface_id(c, f);
	if (ret < 0)
		return ret;
	th1_intf.bInterfaceNumber = ret;

	/* the controller chooses the endpoint; every speed uses the same one */
	t->ep = usb_ep_autoconfig(cdev->gadget, &th1_fs_ep);
	if (!t->ep)
		return -ENODEV;
	th1_hs_ep.bEndpointAddress = th1_fs_ep.bEndpointAddress;

	t->req = usb_ep_alloc_request(t->ep, GFP_KERNEL);
	if (!t->req)
		return -ENOMEM;
	t->req->buf = kmalloc(sizeof(struct th1_report), GFP_KERNEL);
	if (!t->req->buf) {
		ret = -ENOMEM;
		goto free_req;
	}
	t->req->complete = th1_complete;
	t->req->context = t;

	ret = usb_assign_descriptors(f, th1_fs_descs, th1_hs_descs,
				     th1_ss_descs, th1_ss_descs);
	if (ret)
		goto free_buf;
	return 0;

free_buf:
	kfree(t->req->buf);
free_req:
	usb_ep_free_request(t->ep, t->req);
	return ret;
}

static void th1_disable(struct usb_function *f)
{
	struct f_th1 *t = to_f_th1(f);
	unsigned long flags;

	spin_lock_irqsave(&t->lock, flags);
	t->online = false;
	spin_unlock_irqrestore(&t->lock, flags);
	cancel_delayed_work(&t->work);	/* no _sync: may run in atomic context */
	usb_ep_disable(t->ep);		/* completes the request, if queued */
}

static int th1_set_alt(struct usb_function *f, unsigned int intf, unsigned int alt)
{
	struct f_th1 *t = to_f_th1(f);
	unsigned long flags;
	int ret;

	if (alt)
		return -EINVAL;
	if (t->ep->enabled)		/* same configuration selected again */
		th1_disable(f);
	ret = config_ep_by_speed(f->config->cdev->gadget, f, t->ep);
	if (ret)
		return ret;
	ret = usb_ep_enable(t->ep);
	if (ret)
		return ret;
	spin_lock_irqsave(&t->lock, flags);
	t->online = true;
	schedule_delayed_work(&t->work, msecs_to_jiffies(t->period_ms));
	spin_unlock_irqrestore(&t->lock, flags);
	return 0;
}

static int th1_setup(struct usb_function *f, const struct usb_ctrlrequest *c)
{
	struct usb_composite_dev *cdev = f->config->cdev;
	struct f_th1 *t = to_f_th1(f);
	u16 val = le16_to_cpu(c->wValue), len = le16_to_cpu(c->wLength);
	struct th1_info *info = cdev->req->buf;
	unsigned long flags;
	int ret = -EOPNOTSUPP;	/* negative: the composite layer stalls ep0 */

	spin_lock_irqsave(&t->lock, flags);
	switch (c->bRequestType << 8 | c->bRequest) {
	case (USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 | TH1_REQ_GET_INFO:
		*info = (struct th1_info) {
			.proto = TH1_PROTO_VERSION,
			.fw_major = FW_MAJOR,
			.fw_minor = FW_MINOR,
			.led = t->led,
			.period_ms = cpu_to_le16(t->period_ms),
		};
		ret = min_t(u16, len, sizeof(*info));
		break;
	case (USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 | TH1_REQ_SET_PERIOD:
		if (len || val < TH1_PERIOD_MIN || val > TH1_PERIOD_MAX)
			break;
		t->period_ms = val;
		if (t->online && !t->busy)	/* apply now, not after the old period */
			mod_delayed_work(system_wq, &t->work, msecs_to_jiffies(val));
		ret = 0;
		break;
	case (USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 | TH1_REQ_SET_LED:
		if (len || val > 1)
			break;
		t->led = val;
		ret = 0;
		break;
	}
	spin_unlock_irqrestore(&t->lock, flags);

	if (ret >= 0) {
		cdev->req->length = ret;
		cdev->req->zero = ret < len;
		ret = usb_ep_queue(cdev->gadget->ep0, cdev->req, GFP_ATOMIC);
	}
	return ret;
}

/* Process context, after disable(): the only place where waiting is allowed. */
static void th1_unbind(struct usb_configuration *c, struct usb_function *f)
{
	struct f_th1 *t = to_f_th1(f);

	cancel_delayed_work_sync(&t->work);
	usb_free_all_descriptors(f);
	kfree(t->req->buf);
	usb_ep_free_request(t->ep, t->req);
}

static void th1_free_func(struct usb_function *f)
{
	kfree(to_f_th1(f));
}

static struct usb_function *th1_alloc_func(struct usb_function_instance *fi)
{
	struct f_th1 *t = kzalloc(sizeof(*t), GFP_KERNEL);

	if (!t)
		return ERR_PTR(-ENOMEM);
	spin_lock_init(&t->lock);
	INIT_DELAYED_WORK(&t->work, th1_work);
	t->opts = container_of(fi, struct f_th1_opts, fi);
	t->period_ms = TH1_PERIOD_DEFAULT;
	t->func.name = "th1";
	t->func.bind = th1_bind;
	t->func.unbind = th1_unbind;
	t->func.set_alt = th1_set_alt;
	t->func.disable = th1_disable;
	t->func.setup = th1_setup;
	t->func.free_func = th1_free_func;
	return &t->func;
}

/* ---------- configfs instance -------------------------------------------- */

static inline struct f_th1_opts *to_opts(struct config_item *item)
{
	return container_of(to_config_group(item), struct f_th1_opts, fi.group);
}

static ssize_t f_th1_temp_show(struct config_item *item, char *page)
{
	return sysfs_emit(page, "%d\n", READ_ONCE(to_opts(item)->temp));
}

static ssize_t f_th1_temp_store(struct config_item *item, const char *page, size_t len)
{
	s16 v;
	int ret = kstrtos16(page, 0, &v);

	if (ret)
		return ret;
	WRITE_ONCE(to_opts(item)->temp, v);
	return len;
}
CONFIGFS_ATTR(f_th1_, temp);

static ssize_t f_th1_hum_show(struct config_item *item, char *page)
{
	return sysfs_emit(page, "%u\n", READ_ONCE(to_opts(item)->hum));
}

static ssize_t f_th1_hum_store(struct config_item *item, const char *page, size_t len)
{
	u16 v;
	int ret = kstrtou16(page, 0, &v);

	if (ret)
		return ret;
	if (v > 10000)
		return -ERANGE;
	WRITE_ONCE(to_opts(item)->hum, v);
	return len;
}
CONFIGFS_ATTR(f_th1_, hum);

static struct configfs_attribute *th1_attrs[] = {
	&f_th1_attr_temp,
	&f_th1_attr_hum,
	NULL
};

static void th1_attr_release(struct config_item *item)
{
	usb_put_function_instance(&to_opts(item)->fi);
}

static struct configfs_item_operations th1_item_ops = {
	.release = th1_attr_release,
};

static const struct config_item_type th1_func_type = {
	.ct_item_ops = &th1_item_ops,
	.ct_attrs = th1_attrs,
	.ct_owner = THIS_MODULE,
};

static void th1_free_inst(struct usb_function_instance *fi)
{
	kfree(container_of(fi, struct f_th1_opts, fi));
}

static struct usb_function_instance *th1_alloc_inst(void)
{
	struct f_th1_opts *opts = kzalloc(sizeof(*opts), GFP_KERNEL);

	if (!opts)
		return ERR_PTR(-ENOMEM);
	opts->fi.free_func_inst = th1_free_inst;
	opts->temp = 2150;
	opts->hum = 4500;
	config_group_init_type_name(&opts->fi.group, "", &th1_func_type);
	return &opts->fi;
}

DECLARE_USB_FUNCTION_INIT(th1, th1_alloc_inst, th1_alloc_func);
MODULE_AUTHOR("Thierry GAYET");
MODULE_DESCRIPTION("TH-1 thermo-hygrometer USB function");
MODULE_LICENSE("GPL");
