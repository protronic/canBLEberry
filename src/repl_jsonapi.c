/* SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/kernel.h>

#include "berry.h"

#include "co_node.h"
#include "canboss_master.h" /* nach co_node.h (CANopenNode-Typen) */
#include "canboss_berry.h"
#include "jsonapi.h"

#include "berry_io.h"
#include "fw_berry.h"
#include "repl_jsonapi.h"

static int
exec_cb(void *user, const char *code)
{
	ARG_UNUSED(user);
	/* Laeuft im jsonapi-Worker; Ausgabe geht via be_writebuffer
	 * (berry_port.c, Thread-Routing) an jsonapi_repl_out. */
	return canboss_berry_exec(code);
}

void repl_jsonapi_init(void)
{
	/* Eigene VM mit od_*-Bindings (canboss_berry haelt sie intern);
	 * dieselben fw_*- und Board-I/O-Natives wie die NUS-REPL. */
	canboss_berry_init(canboss_master);

	bvm *vm = (bvm *)canboss_berry_vm();

	berry_io_register(vm);
	fw_berry_register(vm);

	jsonapi_set_repl(exec_cb, NULL);
}
