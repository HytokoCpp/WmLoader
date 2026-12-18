// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

/**
 * Тесты, которым нужен эталонный client.jar (профиль, трансформация, режим B) и/или реальное
 * ядро с компилятором (мост, события, реестр в bootstrap). Отдельный таск {@code testGame}.
 */
public final class GameTests {

    private GameTests() {
    }

    public static void main(String[] args) {
        System.exit(TestSuite.run(
                "ProfileResolveTest",
                "TransformSmokeTest",
                "ClassLoaderTest",
                "RedirectTest",
                "RegistryBridgeTest",
                "NativeBridgeTest",
                "NativeEventTest",
                "InjectArgsTest",
                "EventChainTest"));
    }
}
