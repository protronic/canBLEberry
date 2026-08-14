/* SPDX-License-Identifier: Apache-2.0
 *
 * Berry REPL thread: owns the Berry VM and runs be_repl() forever,
 * reading lines from and writing results to the BLE NUS terminal.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "berry.h"
#include "be_repl.h"
#include "berry_io.h"
#include "bb_runtime.h"
#include "nus_io.h"
#include "can_node.h"
#include "fw_berry.h"

LOG_MODULE_REGISTER(berry_repl, CONFIG_LOG_DEFAULT_LEVEL);

#define BANNER \
	"canBLEberry - Berry " BERRY_VERSION " on Zephyr (" CONFIG_BOARD ")\n" \
	"BLE-REPL + CANopen (od_*) + Firmware-Store (fw_*), help() zeigt alles\n"

static char line_buf[CONFIG_CANBLEBERRY_LINE_MAX];
static bvm *repl_vm;

static void repl_idle_tick(void)
{
	bb_runtime_tick(repl_vm);
}

static char *repl_getline(const char *prompt)
{
	be_writestring(prompt);
	nus_io_flush();
	return nus_io_read_line(line_buf, sizeof(line_buf));
}

const char *canbleberry_banner(void)
{
	return BANNER "> ";
}

static void repl_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	berry_io_init();
	nus_io_set_idle_hook(repl_idle_tick);

	for (;;) {
		bvm *vm = be_vm_new();

		if (vm == NULL) {
			LOG_ERR("Berry VM allocation failed");
			k_sleep(K_SECONDS(5));
			continue;
		}
		berry_io_register(vm);
		can_node_berry_register(vm);
		fw_berry_register(vm);
		bb_runtime_load(vm);
		repl_vm = vm;

		be_writestring(BANNER);

		int res = be_repl(vm, repl_getline, NULL);

		if (res == BE_MALLOC_FAIL) {
			be_writestring("!! out of memory, restarting VM\n");
		} else {
			be_writestring("REPL terminated, restarting VM\n");
		}
		repl_vm = NULL;
		nus_io_flush();
		be_vm_delete(vm);
	}
}

K_THREAD_DEFINE(canbleberry_repl, CONFIG_CANBLEBERRY_REPL_STACK_SIZE,
		repl_thread, NULL, NULL, NULL,
		K_PRIO_PREEMPT(10), 0, 0);
