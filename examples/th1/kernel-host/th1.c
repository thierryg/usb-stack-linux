// SPDX-License-Identifier: GPL-2.0-only
/*
 * TH-1 USB thermo-hygrometer: host driver, hwmon and LED class.
 *
 * One interrupt URB is always in flight while the interface is bound and
 * resumed.  Its completion handler stores the latest measurement; sysfs reads
 * return that value without touching the bus.
 *
 * Locking: @lock (spinlock) protects the measurement, shared with the
 * completion handler; @cfg (mutex) serialises SET_PERIOD with the cached
 * period and with resume.
 */
#include <linux/hwmon.h>
#include <linux/jiffies.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/usb.h>
#include <linux/workqueue.h>

#include "../libusb/th1_proto.h"

#define TH1_CTRL_TIMEOUT	1000	/* ms */
#define TH1_RETRY_MS		100

struct th1 {
	struct usb_device *udev;
	struct usb_interface *intf;
	struct urb *urb;
	struct th1_report *buf;		/* DMA-able: allocated on its own */
	struct delayed_work retry;
	struct led_classdev led;
	struct device *hwmon;

	struct mutex cfg;
	unsigned int period_ms;

	spinlock_t lock;
	long temp_mdeg;
	long hum_mpct;
	unsigned long stamp;		/* jiffies of the last valid report */
	bool valid;
};

/* ---------- control requests ------------------------------------------ */

static int th1_get_info(struct th1 *t, struct th1_info *info)
{
	int ret = usb_control_msg_recv(t->udev, 0, TH1_REQ_GET_INFO,
				       USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_INTERFACE,
				       0, t->intf->cur_altsetting->desc.bInterfaceNumber,
				       info, sizeof(*info), TH1_CTRL_TIMEOUT, GFP_KERNEL);

	if (ret)
		return ret;
	return info->proto == TH1_PROTO_VERSION ? 0 : -EPROTONOSUPPORT;
}

static int th1_command(struct th1 *t, u8 req, u16 val, gfp_t gfp)
{
	return usb_control_msg_send(t->udev, 0, req,
				    USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE,
				    val, t->intf->cur_altsetting->desc.bInterfaceNumber,
				    NULL, 0, TH1_CTRL_TIMEOUT, gfp);
}

/* ---------- interrupt endpoint ----------------------------------------- */

static void th1_complete(struct urb *urb)
{
	struct th1 *t = urb->context;
	const struct th1_report *r = t->buf;
	unsigned long flags;
	int ret;

	switch (urb->status) {
	case 0:
		break;
	case -ENOENT:		/* usb_kill_urb(), usb_poison_urb() */
	case -ECONNRESET:	/* usb_unlink_urb() */
	case -ESHUTDOWN:	/* device or controller gone */
		return;
	default:		/* -EPROTO, -EILSEQ, -EPIPE...: defer, never spin */
		dev_dbg(&t->intf->dev, "URB status %d\n", urb->status);
		schedule_delayed_work(&t->retry, msecs_to_jiffies(TH1_RETRY_MS));
		return;
	}

	if (urb->actual_length != sizeof(*r) || r->sync != TH1_SYNC ||
	    r->csum != th1_csum(r)) {
		dev_warn_ratelimited(&t->intf->dev, "malformed report (%u bytes)\n",
				     urb->actual_length);
		goto resubmit;
	}
	spin_lock_irqsave(&t->lock, flags);
	t->temp_mdeg = (s16)le16_to_cpu(r->temp) * 10;
	t->hum_mpct = le16_to_cpu(r->hum) * 10;
	t->stamp = jiffies;
	t->valid = true;
	spin_unlock_irqrestore(&t->lock, flags);

resubmit:
	ret = usb_submit_urb(urb, GFP_ATOMIC);
	if (ret && ret != -EPERM && ret != -ENODEV && ret != -ESHUTDOWN)
		dev_err(&t->intf->dev, "cannot resubmit URB: %d\n", ret);
}

/* Process context: usb_clear_halt() sleeps. */
static void th1_retry(struct work_struct *w)
{
	struct th1 *t = container_of(w, struct th1, retry.work);
	int ret = 0;

	if (t->urb->status == -EPIPE)
		ret = usb_clear_halt(t->udev, t->urb->pipe);
	if (!ret)
		ret = usb_submit_urb(t->urb, GFP_KERNEL);
	if (ret && ret != -EPERM && ret != -ENODEV && ret != -ESHUTDOWN)
		dev_err(&t->intf->dev, "cannot restart: %d\n", ret);
}

/* The order matters: a poisoned URB can no longer schedule the retry work. */
static void th1_stop(struct th1 *t)
{
	usb_poison_urb(t->urb);		/* waits for the completion handler */
	cancel_delayed_work_sync(&t->retry);
}

/*
 * Undo th1_stop().  Poisoning is counted: calling this on an URB that was never
 * poisoned makes the count negative, and every submission fails with -EPERM.
 */
static int th1_restart(struct th1 *t, gfp_t gfp)
{
	usb_unpoison_urb(t->urb);
	return usb_submit_urb(t->urb, gfp);
}

/* ---------- hwmon ------------------------------------------------------ */

static umode_t th1_is_visible(const void *data, enum hwmon_sensor_types type,
			      u32 attr, int channel)
{
	return type == hwmon_chip ? 0644 : 0444;
}

static int th1_read(struct device *dev, enum hwmon_sensor_types type,
		    u32 attr, int channel, long *val)
{
	struct th1 *t = dev_get_drvdata(dev);
	unsigned long max_age;
	int ret = 0;

	mutex_lock(&t->cfg);
	max_age = msecs_to_jiffies(3 * t->period_ms + 500);
	if (type == hwmon_chip)
		*val = t->period_ms;
	mutex_unlock(&t->cfg);
	if (type == hwmon_chip)
		return 0;

	spin_lock_irq(&t->lock);
	if (!t->valid || time_after(jiffies, t->stamp + max_age))
		ret = -ENODATA;		/* nothing yet, or stale */
	else
		*val = type == hwmon_temp ? t->temp_mdeg : t->hum_mpct;
	spin_unlock_irq(&t->lock);
	return ret;
}

static int th1_write(struct device *dev, enum hwmon_sensor_types type,
		     u32 attr, int channel, long val)
{
	struct th1 *t = dev_get_drvdata(dev);
	int ret;

	val = clamp_val(val, TH1_PERIOD_MIN, TH1_PERIOD_MAX);	/* hwmon ABI */
	mutex_lock(&t->cfg);
	ret = th1_command(t, TH1_REQ_SET_PERIOD, val, GFP_KERNEL);
	if (!ret)
		t->period_ms = val;
	mutex_unlock(&t->cfg);
	return ret;
}

static const struct hwmon_ops th1_hwmon_ops = {
	.is_visible = th1_is_visible,
	.read = th1_read,
	.write = th1_write,
};

static const struct hwmon_channel_info * const th1_channels[] = {
	HWMON_CHANNEL_INFO(chip, HWMON_C_UPDATE_INTERVAL),
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT),
	HWMON_CHANNEL_INFO(humidity, HWMON_H_INPUT),
	NULL
};

static const struct hwmon_chip_info th1_chip = {
	.ops = &th1_hwmon_ops,
	.info = th1_channels,
};

/* ---------- LED -------------------------------------------------------- */

static int th1_led_set(struct led_classdev *cdev, enum led_brightness b)
{
	struct th1 *t = container_of(cdev, struct th1, led);

	return th1_command(t, TH1_REQ_SET_LED, !!b, GFP_KERNEL);
}

/* ---------- binding ---------------------------------------------------- */

static void th1_free(void *data)
{
	struct th1 *t = data;

	usb_free_urb(t->urb);
	kfree(t->buf);
	usb_put_dev(t->udev);
}

static int th1_probe(struct usb_interface *intf, const struct usb_device_id *id)
{
	struct usb_device *udev = interface_to_usbdev(intf);
	struct device *dev = &intf->dev;
	struct usb_endpoint_descriptor *ep;
	struct th1_info info;
	struct th1 *t;
	int ret;

	/* 1. never trust the descriptors */
	ret = usb_find_int_in_endpoint(intf->cur_altsetting, &ep);
	if (ret)
		return dev_err_probe(dev, ret, "no interrupt IN endpoint\n");
	if (usb_endpoint_maxp(ep) < sizeof(struct th1_report))
		return dev_err_probe(dev, -EINVAL, "endpoint too small\n");

	/* 2. allocate; th1_free() runs after disconnect() has returned */
	t = devm_kzalloc(dev, sizeof(*t), GFP_KERNEL);
	if (!t)
		return -ENOMEM;
	t->intf = intf;
	mutex_init(&t->cfg);
	spin_lock_init(&t->lock);
	INIT_DELAYED_WORK(&t->retry, th1_retry);
	t->udev = usb_get_dev(udev);
	t->urb = usb_alloc_urb(0, GFP_KERNEL);
	t->buf = kmalloc(sizeof(*t->buf), GFP_KERNEL);
	ret = devm_add_action_or_reset(dev, th1_free, t);
	if (ret)
		return ret;
	if (!t->urb || !t->buf)
		return -ENOMEM;
	usb_set_intfdata(intf, t);

	/* 3. talk to the device */
	ret = th1_get_info(t, &info);
	if (ret)
		return dev_err_probe(dev, ret, "GET_INFO failed\n");
	t->period_ms = le16_to_cpu(info.period_ms);

	usb_fill_int_urb(t->urb, udev, usb_rcvintpipe(udev, ep->bEndpointAddress),
			 t->buf, sizeof(*t->buf), th1_complete, t, ep->bInterval);
	ret = usb_submit_urb(t->urb, GFP_KERNEL);
	if (ret)
		return dev_err_probe(dev, ret, "cannot submit URB\n");

	/* 4. publish last: user space can call us from here on */
	t->hwmon = hwmon_device_register_with_info(dev, "th1", t, &th1_chip, NULL);
	if (IS_ERR(t->hwmon)) {
		ret = PTR_ERR(t->hwmon);
		goto stop;
	}
	t->led.name = "th1::status";
	t->led.max_brightness = 1;
	t->led.brightness = info.led;
	t->led.brightness_set_blocking = th1_led_set;
	t->led.flags = LED_HW_PLUGGABLE | LED_RETAIN_AT_SHUTDOWN;
	ret = led_classdev_register(dev, &t->led);
	if (ret)
		goto unregister;

	dev_info(dev, "TH-1 firmware %u.%u, period %u ms\n",
		 info.fw_major, info.fw_minor, t->period_ms);
	return 0;

unregister:
	hwmon_device_unregister(t->hwmon);
stop:
	th1_stop(t);
	return ret;
}

/*
 * led_classdev_unregister() flushes its work item BEFORE it removes the sysfs
 * files: a write in between queues the work again, on memory about to be freed.
 * Refuse writes first, then the flush is final.
 */
static void th1_led_unregister(struct th1 *t)
{
	mutex_lock(&t->led.led_access);
	led_sysfs_disable(&t->led);
	mutex_unlock(&t->led.led_access);
	led_classdev_unregister(&t->led);
}

static void th1_disconnect(struct usb_interface *intf)
{
	struct th1 *t = usb_get_intfdata(intf);

	/* reverse order: close the doors to user space, then stop the I/O */
	th1_led_unregister(t);
	hwmon_device_unregister(t->hwmon);
	th1_stop(t);
	/* devm frees the rest once this function has returned */
}

/* ---------- power management and reset --------------------------------- */

static int th1_suspend(struct usb_interface *intf, pm_message_t message)
{
	th1_stop(usb_get_intfdata(intf));
	return 0;
}

static int th1_resume(struct usb_interface *intf)
{
	return th1_restart(usb_get_intfdata(intf), GFP_NOIO);
}

/* The device was reset: it is back to its defaults, restore our settings. */
static int th1_reset_resume(struct usb_interface *intf)
{
	struct th1 *t = usb_get_intfdata(intf);
	int ret;

	mutex_lock(&t->cfg);
	ret = th1_command(t, TH1_REQ_SET_PERIOD, t->period_ms, GFP_NOIO);
	mutex_unlock(&t->cfg);
	if (!ret)
		ret = th1_command(t, TH1_REQ_SET_LED, !!t->led.brightness, GFP_NOIO);
	if (ret)
		dev_warn(&intf->dev, "settings not restored: %d\n", ret);
	return th1_restart(t, GFP_NOIO);
}

static int th1_pre_reset(struct usb_interface *intf)
{
	th1_stop(usb_get_intfdata(intf));
	return 0;
}

static const struct usb_device_id th1_ids[] = {
	{ USB_DEVICE_INTERFACE_CLASS(TH1_VID, TH1_PID, USB_CLASS_VENDOR_SPEC) },
	{ }
};
MODULE_DEVICE_TABLE(usb, th1_ids);

static struct usb_driver th1_driver = {
	.name = "th1",
	.id_table = th1_ids,
	.probe = th1_probe,
	.disconnect = th1_disconnect,
	.suspend = th1_suspend,
	.resume = th1_resume,
	.reset_resume = th1_reset_resume,
	.pre_reset = th1_pre_reset,
	.post_reset = th1_reset_resume,
};
module_usb_driver(th1_driver);

MODULE_AUTHOR("Thierry GAYET");
MODULE_DESCRIPTION("TH-1 USB thermo-hygrometer: hwmon and LED");
MODULE_LICENSE("GPL");
