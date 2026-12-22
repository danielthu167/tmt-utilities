// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "platform_macos.h"
#include "test_util.h"

#include <net/if.h>
#include <net/if_types.h>

int main(void)
{
    const unsigned int up = IFF_UP | IFF_RUNNING;

    CHECK(pulse_macos_interface_included("en0", up, IFT_ETHER) == 1);
    CHECK(pulse_macos_interface_included("en5", up, IFT_ETHER) == 1);
    CHECK(pulse_macos_interface_included("en1", IFF_UP, IFT_ETHER) == 0);        /* not running */
    CHECK(pulse_macos_interface_included("en2", 0, IFT_ETHER) == 0);             /* down */
    CHECK(pulse_macos_interface_included("lo0", up | IFF_LOOPBACK, IFT_LOOP) == 0);
    CHECK(pulse_macos_interface_included("awdl0", up, IFT_ETHER) == 0);
    CHECK(pulse_macos_interface_included("llw0", up, IFT_ETHER) == 0);
    CHECK(pulse_macos_interface_included("bridge0", up, IFT_BRIDGE) == 0);
    CHECK(pulse_macos_interface_included("ap1", up, IFT_ETHER) == 0);
    CHECK(pulse_macos_interface_included("anpi0", up, IFT_ETHER) == 0);
    CHECK(pulse_macos_interface_included("utun3", up, IFT_OTHER) == 0);
    CHECK(pulse_macos_interface_included("gif0", up, IFT_GIF) == 0);
    CHECK(pulse_macos_interface_included("anri0", up, IFT_ETHER) == 0);         /* device-to-device link */
    CHECK(pulse_macos_interface_included("vmenet0", up, IFT_ETHER) == 0);       /* VM interface */
    CHECK(pulse_macos_interface_included("feth0", up, IFT_ETHER) == 0);         /* fake ethernet */
    CHECK(pulse_macos_interface_included("en13", up, IFT_ETHER) == 1);          /* only the primary rule drops it */

    return TEST_RESULT();
}
