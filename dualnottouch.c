/*
 * DualNot serial touchscreen driver
 *
 * Based on MicroTouch driver (drivers/input/touchscreen/mtouch.c)
 * Copyright (c) 2004 Vojtech Pavlik
 * and Dan Streetman <ddstreet@ieee.org>
 */

/*
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published
 * by the Free Software Foundation.
 */

#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/input.h>
#include <linux/serio.h>
#include <linux/init.h>

#define DRIVER_DESC	"DualNot serial touchscreen driver"

MODULE_AUTHOR("!!FreeSw <freesoftware@dualnot.com>");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL");

/*
 * Definitions & global arrays.
 */

#define TR_FORMAT_STATUS_BYTE	0x40

#define TR_LENGTH 10

#define TR_MIN_XC 0x01B0
#define TR_MAX_XC 0x066F
#define TR_MIN_YC 0x01B0
#define TR_MAX_YC 0x067F

/*
 * Per-touchscreen data.
 */

struct tr {
	struct input_dev *dev;
	struct serio *serio;
	int idx;
	unsigned char data[TR_LENGTH];
	char phys[32];
    int status;
};

enum {COMMAND_RESPONSE, RAW_DATA, WAITING};

static void report_and_sync(struct input_dev *dev, unsigned char *data)
{
    int tch;
    switch (data[0] & 0x98)
    {
        case 0x88:
            input_report_abs(dev, ABS_Y, (data[1] << 4) | (data[2] >> 3));
            input_report_abs(dev, ABS_X, (data[3] << 4) | (data[4] >> 3));
            //printk("%X-%X...%X-%X... %X.%X\n", data[1], data[2], data[3], data[4], (data[1] << 4) | (data[2] >> 3), (data[3] << 4) | (data[4] >> 3));
            tch = data[0] & 0x40 ? 1 : 0;
            input_report_key(dev, BTN_TOUCH, tch);
            input_sync(dev);
            break;
        case 0x98:
            input_report_abs(dev, ABS_X, (data[1] >> 4) | (data[2] << 5));
            input_report_abs(dev, ABS_Y, ((((data[3] >> 4) | (data[4] << 5)) * 3) / 4));
            tch = data[0] & 0x40 ? 1 : 0;
            input_report_key(dev, BTN_TOUCH, tch);
            input_sync(dev);
            break;
        default:
            printk("defl\n");
            break;
    }
}

static irqreturn_t tr_interrupt(struct serio *serio,
		unsigned char data, unsigned int flags)
{
    struct tr *tr = serio_get_drvdata(serio);

    tr->data[tr->idx++] = data;
    switch (tr->status)
    {
        case WAITING:
            if ((data & 0x80) == 0x80)
                tr->status = RAW_DATA;
            else
            {
                tr->status = COMMAND_RESPONSE;
                goto CMDRES;
            }
            break;
        case RAW_DATA:
            if (tr->idx == 5)
            {
                report_and_sync(tr->dev, tr->data);
                tr->idx = 0;
                tr->status = WAITING;
            }
            break;
        case COMMAND_RESPONSE:
CMDRES:
            printk("Response...%s\n", tr->data);
            tr->idx = 0;
            tr->status = WAITING;
            break;
    }

    return IRQ_HANDLED;
}

/*
 * tr_disconnect() is the opposite of tr_connect()
 */

static void tr_disconnect(struct serio *serio)
{
	struct tr *tr = serio_get_drvdata(serio);

	input_get_device(tr->dev);
	input_unregister_device(tr->dev);
	serio_close(serio);
	serio_set_drvdata(serio, NULL);
	input_put_device(tr->dev);
	kfree(tr);
}

/*
 * tr_connect() is the routine that is called when someone adds a
 * new serio device that supports the Touchright protocol and registers it as
 * an input device.
 */

static int tr_connect(struct serio *serio, struct serio_driver *drv)
{
	struct tr *tr;
	struct input_dev *input_dev;
	int err;

	tr = kzalloc(sizeof(struct tr), GFP_KERNEL);
	input_dev = input_allocate_device();
	if (!tr || !input_dev) {
		err = -ENOMEM;
		goto fail1;
	}

	tr->serio = serio;
	tr->dev = input_dev;
    tr->status = WAITING;
	snprintf(tr->phys, sizeof(tr->phys), "%s/input0", serio->phys);

	input_dev->name = "DualNot Serial TouchScreen";
	input_dev->phys = tr->phys;
	input_dev->id.bustype = BUS_RS232;
	input_dev->id.vendor = SERIO_TOUCHRIGHT;
	input_dev->id.product = 0;
	input_dev->id.version = 0x0100;
	input_dev->dev.parent = &serio->dev;
	input_dev->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_ABS);
	input_dev->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);
	input_set_abs_params(tr->dev, ABS_X, TR_MIN_XC, TR_MAX_XC, 0, 0);
	input_set_abs_params(tr->dev, ABS_Y, TR_MIN_YC, TR_MAX_YC, 0, 0);

	serio_set_drvdata(serio, tr);

	err = serio_open(serio, drv);
	if (err)
		goto fail2;

	err = input_register_device(tr->dev);
	if (err)
		goto fail3;

	return 0;

 fail3:	serio_close(serio);
 fail2:	serio_set_drvdata(serio, NULL);
 fail1:	input_free_device(input_dev);
	kfree(tr);
	return err;
}

/*
 * The serio driver structure.
 */

static struct serio_device_id tr_serio_ids[] = {
	{
		.type	= SERIO_RS232,
		.proto	= 0x40,
		.id	= SERIO_ANY,
		.extra	= SERIO_ANY,
	},
	{ 0 }
};

MODULE_DEVICE_TABLE(serio, tr_serio_ids);

static struct serio_driver tr_drv = {
	.driver		= {
		.name	= "DualNot",
	},
	.description	= DRIVER_DESC,
	.id_table	= tr_serio_ids,
	.interrupt	= tr_interrupt,
	.connect	= tr_connect,
	.disconnect	= tr_disconnect,
};

/*
 * The functions for inserting/removing us as a module.
 */

static int __init tr_init(void)
{
	return serio_register_driver(&tr_drv);
}

static void __exit tr_exit(void)
{
	serio_unregister_driver(&tr_drv);
}

module_init(tr_init);
module_exit(tr_exit);
