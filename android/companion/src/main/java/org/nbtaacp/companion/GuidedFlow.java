package org.nbtaacp.companion;

import java.io.IOException;

/** Keep the installer's running-slot veto. Boot and prove the alternate slot first. */
final class GuidedFlow {
    static boolean usable(Slots.Card slot) {
        return slot.health!=Slots.Health.EMPTY && slot.health!=Slots.Health.BROKEN && !slot.version.isEmpty();
    }

    static boolean allowed(Slots slots, String target, boolean fromMore, boolean writing) {
        Slots.Health spare=(target.equals("a") ? slots.b : slots.a).health;
        return !writing && (target.equals("a") || target.equals("b")) && target.equals(slots.running)
                && (fromMore || spare==Slots.Health.EMPTY || spare==Slots.Health.BROKEN);
    }

    static boolean proven(Slots slots, String slot, String version) {
        return slot.equals(slots.running) && slot.equals(slots.selected) && !version.isEmpty()
                && slots.bootVersion.equals(version) && (slot.equals("a") ? slots.a : slots.b).version.equals(version)
                && (slot.equals("a") ? slots.a : slots.b).health==Slots.Health.PROVEN;
    }

    static void requireReady(Slots slots, String target, String version, String expectedHash, String actualHash)
            throws IOException {
        if (!expectedHash.equals(actualHash) || !proven(slots,target.equals("a")?"b":"a",version))
            throw new IOException("Check the package and wait for the other slot to be proven.");
    }
}
