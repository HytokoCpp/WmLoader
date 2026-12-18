// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.lang.reflect.Method;
import java.util.Collection;

/**
 * Дочерний процесс: настоящий {@code Bootstrap.bootStrap()} под агентом. Проверяет, что контент
 * зарегистрирован до заморозки реестров и что у состояний блока есть id (без досчёта было бы −1).
 */
public final class RegistryProbe {

    public static void main(String[] args) throws Exception {
        Class<?> shared = Class.forName("net.minecraft.SharedConstants");
        shared.getMethod("tryDetectVersion").invoke(null);
        Class<?> bootstrap = Class.forName("net.minecraft.server.Bootstrap");
        long started = System.nanoTime();
        bootstrap.getMethod("bootStrap").invoke(null);
        System.out.println("PROBE_BOOTSTRAP_MS=" + (System.nanoTime() - started) / 1_000_000);

        Class<?> builtIn = Class.forName("net.minecraft.core.registries.BuiltInRegistries");
        Object blockRegistry = builtIn.getField("BLOCK").get(null);
        Object itemRegistry = builtIn.getField("ITEM").get(null);

        boolean blockPresent = keysContain(blockRegistry, TestBlockContent.BLOCK_ID);
        boolean itemPresent = keysContain(itemRegistry, TestBlockContent.ITEM_ID);
        System.out.println("PROBE_BLOCK_PRESENT=" + blockPresent);
        System.out.println("PROBE_ITEM_PRESENT=" + itemPresent);

        Class<?> identifier = Class.forName("net.minecraft.resources.Identifier");
        Object id = identifier.getMethod("parse", String.class).invoke(null, TestBlockContent.BLOCK_ID);
        Object optional = blockRegistry.getClass().getMethod("get", identifier).invoke(blockRegistry, id);
        Object holder = ((java.util.Optional<?>) optional).orElseThrow();
        Object block = holder.getClass().getMethod("value").invoke(holder);

        Class<?> blockClass = Class.forName("net.minecraft.world.level.block.Block");
        Method getId = blockClass.getMethod("getId", Class.forName("net.minecraft.world.level.block.state.BlockState"));
        Object stateRegistry = blockClass.getField("BLOCK_STATE_REGISTRY").get(null);
        Method rawGetId = stateRegistry.getClass().getMethod("getId", Object.class);
        Object definition = blockClass.getMethod("getStateDefinition").invoke(block);
        Collection<?> states = (Collection<?>) definition.getClass().getMethod("getPossibleStates").invoke(definition);
        Object firstState = states.iterator().next();
        int registeredId = (int) getId.invoke(null, firstState);
        int registeredRaw = (int) rawGetId.invoke(stateRegistry, firstState);
        System.out.println("PROBE_STATES=" + states.size());
        System.out.println("PROBE_STATE_ID=" + registeredId);
        System.out.println("PROBE_STATE_ID_DIRECT=" + registeredRaw);

        // контрольная ловушка: блок, зарегистрированный в обход моста, остаётся без id состояний
        Object rawBlock = TestBlockContent.rawBlock;
        Object rawDefinition = blockClass.getMethod("getStateDefinition").invoke(rawBlock);
        Collection<?> rawStates =
                (Collection<?>) rawDefinition.getClass().getMethod("getPossibleStates").invoke(rawDefinition);
        Object rawState = rawStates.iterator().next();
        System.out.println("PROBE_RAW_ID=" + rawGetId.invoke(stateRegistry, rawState));

        // JVM-верификация трансформированных классов: загружаем и инициализируем серверную часть,
        // чтобы VerifyError в инъецированном байткоде не мог спрятаться до запуска клиента.
        String[] serverSide = {
            "net.minecraft.world.item.ItemStack",
            "net.minecraft.world.level.block.state.BlockBehaviour$BlockStateBase",
            "net.minecraft.server.Bootstrap",
            "net.minecraft.core.registries.BuiltInRegistries",
            "net.minecraft.world.entity.player.Player",
            "net.minecraft.server.MinecraftServer",
            "net.minecraft.world.item.CreativeModeTab"
        };
        int verified = 0;
        for (String name : serverSide) {
            try {
                Class<?> type = Class.forName(name, true, RegistryProbe.class.getClassLoader());
                type.getDeclaredMethods();
                verified++;
            } catch (VerifyError e) {
                System.out.println("PROBE_VERIFY_FAIL=" + name + " " + e.getMessage());
                System.exit(1);
            }
        }
        System.out.println("PROBE_VERIFIED=" + verified);

        // все состояния всех зарегистрированных блоков обязаны иметь id
        boolean allStatesOk = true;
        for (String blockId : new String[] {TestBlockContent.BLOCK_ID, "wmexample:glow_cube"}) {
            Object parsedId = identifier.getMethod("parse", String.class).invoke(null, blockId);
            Object optionalBlock = blockRegistry.getClass().getMethod("get", identifier).invoke(blockRegistry, parsedId);
            Object holderBlock = ((java.util.Optional<?>) optionalBlock).orElse(null);
            if (holderBlock == null) {
                if (blockId.startsWith("wmexample:")) {
                    continue; // контент из content.json мог не объявиться, это ловит отдельная проверка
                }
                allStatesOk = false;
                continue;
            }
            Object value = holderBlock.getClass().getMethod("value").invoke(holderBlock);
            Object def = blockClass.getMethod("getStateDefinition").invoke(value);
            Collection<?> stateList = (Collection<?>) def.getClass().getMethod("getPossibleStates").invoke(def);
            for (Object state : stateList) {
                if ((int) rawGetId.invoke(stateRegistry, state) < 0) {
                    allStatesOk = false;
                }
            }
        }
        System.out.println("PROBE_STATE_IDS_OK=" + allStatesOk);

        boolean contentJson = keysContain(itemRegistry, "wmexample:glow_dust")
                && keysContain(blockRegistry, "wmexample:glow_cube");
        System.out.println("PROBE_CONTENT_JSON=" + contentJson);

        // креатив: строим вкладку «строительные блоки» и проверяем, что туда попал наш предмет
        boolean tabHasItem = false;
        try {
            Class<?> tabs = Class.forName("net.minecraft.world.item.CreativeModeTabs");
            Class<?> resourceKey = Class.forName("net.minecraft.resources.ResourceKey");
            Object tabRegistry = builtIn.getField("CREATIVE_MODE_TAB").get(null);
            java.lang.reflect.Field keyField = tabs.getDeclaredField("BUILDING_BLOCKS");
            keyField.setAccessible(true);
            Object buildingKey = keyField.get(null);
            Object tab = tabRegistry.getClass().getMethod("getValue", resourceKey).invoke(tabRegistry, buildingKey);
            // мост креатива вызывается и напрямую: проверяем саму логику добавления,
            // независимо от того, смог ли vanilla-генератор отработать без уровня
            try {
                Class<?> bridge = Class.forName("net.wmloader.registry.CreativeTabBridge");
                bridge.getMethod("onTabBuilt", Object.class).invoke(null, tab);
            } catch (ReflectiveOperationException | RuntimeException ignored) {
                // маршрут advice проверяется живым клиентом
            }
            // связываем компоненты так же, как это делает игра при входе в мир
            try {
                Object initializers = builtIn.getField("DATA_COMPONENT_INITIALIZERS").get(null);
                Class<?> providerClass = Class.forName("net.minecraft.core.HolderLookup$Provider");
                Object providerForComponents = Class.forName("net.minecraft.core.RegistryAccess").getField("EMPTY").get(null);
                Object pending = initializers.getClass().getMethod("build", providerClass)
                        .invoke(initializers, providerForComponents);
                for (Object entry : (java.util.List<?>) pending) {
                    entry.getClass().getMethod("apply").invoke(entry);
                }
                System.out.println("PROBE_COMPONENTS_BOUND=true");
            } catch (ReflectiveOperationException | RuntimeException e) {
                Throwable cause = e;
                while (cause.getCause() != null) {
                    cause = cause.getCause();
                }
                System.out.println("PROBE_COMPONENTS_ERROR=" + cause);
            }
            Class<?> paramsClass = Class.forName("net.minecraft.world.item.CreativeModeTab$ItemDisplayParameters");
            Object flags = Class.forName("net.minecraft.world.flag.FeatureFlags").getField("VANILLA_SET").get(null);
            Object provider = Class.forName("net.minecraft.core.RegistryAccess").getField("EMPTY").get(null);
            Object params = paramsClass.getConstructors()[0].newInstance(flags, true, provider);
            tab.getClass().getMethod("buildContents", paramsClass).invoke(tab, params);
            Collection<?> display = (Collection<?>) tab.getClass().getMethod("getDisplayItems").invoke(tab);
            Class<?> blockItemClass = Class.forName("net.minecraft.world.item.BlockItem");
            for (Object stack : display) {
                Object item = stack.getClass().getMethod("getItem").invoke(stack);
                if (blockItemClass.isInstance(item)) {
                    String itemId = String.valueOf(item.getClass().getMethod("toString").invoke(item));
                    Object desc = item.getClass().getMethod("getDescriptionId").invoke(item);
                    if (String.valueOf(desc).contains("glow_cube")) {
                        tabHasItem = true;
                    }
                }
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            Throwable cause = e;
            while (cause.getCause() != null) {
                cause = cause.getCause();
            }
            System.out.println("PROBE_TAB_ERROR=" + cause);
        }
        System.out.println("PROBE_TAB_HAS_ITEM=" + tabHasItem);

        int brokenStates = (int) Class.forName("net.wmloader.registry.RegistryBridge")
                .getMethod("auditStates").invoke(null);
        System.out.println("PROBE_AUDIT_BROKEN=" + brokenStates);

        boolean ok = blockPresent && itemPresent && registeredId != -1 && registeredRaw != -1
                && allStatesOk && brokenStates == 0;
        System.out.println(ok ? "PROBE_OK" : "PROBE_FAIL");
        System.exit(ok ? 0 : 1);
    }

    private static boolean keysContain(Object registry, String id) throws Exception {
        Object keySet = registry.getClass().getMethod("keySet").invoke(registry);
        for (Object key : (Iterable<?>) keySet) {
            if (String.valueOf(key).equals(id)) {
                return true;
            }
        }
        return false;
    }
}
