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
        Object definition = blockClass.getMethod("getStateDefinition").invoke(block);
        Collection<?> states = (Collection<?>) definition.getClass().getMethod("getPossibleStates").invoke(definition);
        Object firstState = states.iterator().next();
        int registeredId = (int) getId.invoke(null, firstState);
        System.out.println("PROBE_STATES=" + states.size());
        System.out.println("PROBE_STATE_ID=" + registeredId);

        // контрольная ловушка: блок, созданный в обход моста, остаётся без id
        Class<?> blockProperties = Class.forName("net.minecraft.world.level.block.state.BlockBehaviour$Properties");
        Class<?> resourceKey = Class.forName("net.minecraft.resources.ResourceKey");
        Object blockRegistryKey = Class.forName("net.minecraft.core.registries.Registries").getField("BLOCK").get(null);
        Object strayId = identifier.getMethod("parse", String.class).invoke(null, "wmloader:stray_block");
        Object strayKey = resourceKey.getMethod("create", resourceKey, identifier).invoke(null, blockRegistryKey, strayId);
        Object props = blockProperties.getMethod("of").invoke(null);
        blockProperties.getMethod("setId", resourceKey).invoke(props, strayKey);
        Object stray = blockClass.getConstructor(blockProperties).newInstance(props);
        Object strayDefinition = blockClass.getMethod("getStateDefinition").invoke(stray);
        Collection<?> strayStates =
                (Collection<?>) strayDefinition.getClass().getMethod("getPossibleStates").invoke(strayDefinition);
        System.out.println("PROBE_STRAY_ID=" + getId.invoke(null, strayStates.iterator().next()));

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

        boolean ok = blockPresent && itemPresent && registeredId != -1;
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
