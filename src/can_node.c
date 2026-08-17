/* SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <string.h>

#include "co_node.h"
#include "canboss_master.h" /* nach co_node.h (CANopenNode-Typen) */
#include "canboss_berry.h"

#include "can_node.h"

LOG_MODULE_REGISTER(can_node, CONFIG_LOG_DEFAULT_LEVEL);

int can_node_start(void)
{
	const cb_can_backend_t *backend = cb_can_backend_find("zephyr");

	/* OD-Konfiguration muss den Stack ueberleben */
	static CO_config_t master_config;

	memset(&master_config, 0, sizeof(master_config));
	canboss_master_INIT_CONFIG(master_config);
#if ((CO_CONFIG_GTW)&CO_CONFIG_GTW_ASCII) != 0
	master_config.CNT_GTWA = 1; /* Gateway-ASCII fuer jsonapi ({"gtwa":...}) */
#endif

	if (cb_co_start(canboss_master, &master_config, backend, "zephyr,canbus",
			CONFIG_CANBLEBERRY_CAN_BITRATE,
			CONFIG_CANBLEBERRY_NODE_ID) != 0) {
		LOG_WRN("CANopen offline: %s", cb_co_error());
		return -1;
	}

	LOG_INF("CANopen up (node %d)", CONFIG_CANBLEBERRY_NODE_ID);
	return 0;
}

const char *can_node_error(void)
{
	return cb_co_error();
}

bool can_node_online(void)
{
	return cb_co_connected();
}

void can_node_berry_register(void *vm)
{
	canboss_berry_register(vm, canboss_master);
}
