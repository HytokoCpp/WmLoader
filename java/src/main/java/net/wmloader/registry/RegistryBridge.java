// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.registry;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
import net.wmloader.runtime.WmLog;

/**
 * Регистрация контента модов в реестрах Minecraft и — обязательно — досчёт id состояний блоков.
 *
 * Почему досчёт нужен (WMLO-4 §2.3): {@code Block.BLOCK_STATE_REGISTRY} (публичный
 * {@code IdMapper<BlockState>}) наполняется в {@code static}-блоке {@code Blocks}, который
 * выполняется ДО нашей регистрации. Без повторного прохода {@code getId(state)} вернёт −1,
 * и обновления блоков по сети и рендер ломаются.
 *
 * Доступ к классам игры — через отражение: java/** не должен зависеть от jar игры на этапе
 * компиляции (иначе «новая версия = новый JSON» превращается в «новая версия = пересборка»).
 * Вызовов здесь единицы и только на старте, стоимость отражения не важна.
 */
public final class RegistryBridge {

    private static final AtomicBoolean RAN = new AtomicBoolean();
    private static final List<String> registered = new ArrayList<>();

    private RegistryBridge() {
    }

    /** Поставщик контента: Java-сторона мода объявляет предметы и блоки. */
    public interface ModContent {
        void declare(Registrar registrar);
    }

    /** Приёмник объявлений. Объекты создаёт мод; мост не знает, как их конструировать. */
    public interface Registrar {
        void registerBlock(String id, Object block);

        void registerItem(String id, Object item);
    }

    /**
     * Регистрация всего объявленного контента. Идемпотентна: повторный вход (например, при
     * повторном bootstrap в тестовом харнессе) ничего не дублирует.
     */
    public static int run(Path home, List<String> providers) {
        if (!RAN.compareAndSet(false, true)) {
            WmLog.warn("RegistryBridge: повторный вызов проигнорирован");
            return 0;
        }
        if (providers == null || providers.isEmpty()) {
            WmLog.info("RegistryBridge: контента нет (contentProviders пуст)");
            return 0;
        }
        Mc mc;
        try {
            mc = Mc.load();
        } catch (ReflectiveOperationException e) {
            WmLog.error("RegistryBridge: классы реестров Minecraft недоступны: " + e);
            return 0;
        }

        Registrar registrar = new Registrar() {
            @Override
            public void registerBlock(String id, Object block) {
                mc.register(mc.blockRegistry, mc.blockKey, id, block, "block");
                mc.addStates(block);
            }

            @Override
            public void registerItem(String id, Object item) {
                mc.register(mc.itemRegistry, mc.itemKey, id, item, "item");
            }
        };

        for (String provider : providers) {
            try {
                Class<?> type = Class.forName(provider, true, ClassLoader.getSystemClassLoader());
                ModContent content = (ModContent) type.getDeclaredConstructor().newInstance();
                content.declare(registrar);
                WmLog.info("RegistryBridge: контент " + provider + " объявлен");
            } catch (ReflectiveOperationException | RuntimeException e) {
                WmLog.error("RegistryBridge: поставщик " + provider + " не отработал: " + e, e);
            }
        }

        WmLog.info("RegistryBridge: зарегистрировано " + registered.size() + " записей " + registered);
        return registered.size();
    }

    /** Хендлер fallback-подмены {@code freeze()} внутри {@code bootStrap}: регистрируем и замораживаем. */
    public static void runForBootstrap() {
        try {
            Path home = net.wmloader.runtime.WmRuntime.get() == null
                    ? Path.of(".").toAbsolutePath()
                    : net.wmloader.runtime.WmRuntime.get().home();
            List<String> providers = net.wmloader.runtime.WmRuntime.get() == null
                    ? List.of()
                    : net.wmloader.runtime.WmRuntime.get().contentProviders();
            run(home, providers);
        } catch (RuntimeException e) {
            WmLog.error("RegistryBridge: регистрация перед freeze не удалась: " + e, e);
        }
        try {
            Mc.load().freeze();
        } catch (ReflectiveOperationException | RuntimeException e) {
            WmLog.error("RegistryBridge: настоящий freeze() не выполнен: " + e, e);
        }
    }

    public static List<String> registeredIds() {
        return List.copyOf(registered);
    }

    /** Отражение по классам игры: единственное место с именами Minecraft. */
    private static final class Mc {

        final Object blockRegistry;
        final Object itemRegistry;
        final Object blockKey;
        final Object itemKey;
        final Object registrationInfo;
        final Method register;
        final Method resourceKeyCreate;
        final Method identifierParse;
        final Object blockStateRegistry;
        final Method idMapperAdd;
        final Method initCache;
        final Method freeze;

        private Mc(
                Object blockRegistry,
                Object itemRegistry,
                Object blockKey,
                Object itemKey,
                Object registrationInfo,
                Method register,
                Method resourceKeyCreate,
                Method identifierParse,
                Object blockStateRegistry,
                Method idMapperAdd,
                Method initCache,
                Method freeze) {
            this.blockRegistry = blockRegistry;
            this.itemRegistry = itemRegistry;
            this.blockKey = blockKey;
            this.itemKey = itemKey;
            this.registrationInfo = registrationInfo;
            this.register = register;
            this.resourceKeyCreate = resourceKeyCreate;
            this.identifierParse = identifierParse;
            this.blockStateRegistry = blockStateRegistry;
            this.idMapperAdd = idMapperAdd;
            this.initCache = initCache;
            this.freeze = freeze;
        }

        static Mc load() throws ReflectiveOperationException {
            Class<?> builtIn = Class.forName("net.minecraft.core.registries.BuiltInRegistries");
            Class<?> registries = Class.forName("net.minecraft.core.registries.Registries");
            Class<?> writable = Class.forName("net.minecraft.core.WritableRegistry");
            Class<?> resourceKey = Class.forName("net.minecraft.resources.ResourceKey");
            Class<?> identifier = Class.forName("net.minecraft.resources.Identifier");
            Class<?> registrationInfo = Class.forName("net.minecraft.core.RegistrationInfo");
            Class<?> block = Class.forName("net.minecraft.world.level.block.Block");
            Class<?> idMapper = Class.forName("net.minecraft.core.IdMapper");
            Class<?> blockStateBase = Class.forName("net.minecraft.world.level.block.state.BlockBehaviour$BlockStateBase");

            Method register = writable.getMethod("register", resourceKey, Object.class, registrationInfo);
            register.setAccessible(true);
            Method resourceKeyCreate = resourceKey.getMethod("create", resourceKey, identifier);
            resourceKeyCreate.setAccessible(true);
            Method identifierParse = identifier.getMethod("parse", String.class);
            identifierParse.setAccessible(true);
            Method idMapperAdd = idMapper.getMethod("add", Object.class);
            idMapperAdd.setAccessible(true);
            Method initCache = blockStateBase.getMethod("initCache");
            initCache.setAccessible(true);
            Method freeze = builtIn.getDeclaredMethod("freeze");
            freeze.setAccessible(true);

            if (builtIn.getField("REGISTRY").get(null) == null) {
                throw new IllegalStateException("BuiltInRegistries.REGISTRY ещё не инициализирован");
            }
            Object blockStateRegistry = block.getField("BLOCK_STATE_REGISTRY").get(null);
            Object blockRegistry = builtIn.getField("BLOCK").get(null);
            Object itemRegistry = builtIn.getField("ITEM").get(null);
            Object blockKey = registries.getField("BLOCK").get(null);
            Object itemKey = registries.getField("ITEM").get(null);
            Object registrationInfoValue = registrationInfo.getField("BUILT_IN").get(null);

            return new Mc(blockRegistry, itemRegistry, blockKey, itemKey, registrationInfoValue, register,
                    resourceKeyCreate, identifierParse, blockStateRegistry, idMapperAdd, initCache, freeze);
        }

        void register(Object registry, Object registryKey, String id, Object value, String what) {
            try {
                Object key = resourceKeyCreate.invoke(null, registryKey, identifierParse.invoke(null, id));
                register.invoke(registry, key, value, registrationInfo);
                registered.add(what + " " + id);
            } catch (InvocationTargetException e) {
                Throwable cause = e.getCause() == null ? e : e.getCause();
                throw new IllegalStateException("не зарегистрирован " + what + " " + id + ": " + cause, cause);
            } catch (IllegalAccessException e) {
                throw new IllegalStateException("нет доступа к Registry.register для " + id, e);
            }
        }

        void addStates(Object block) {
            try {
                Object definition = block.getClass().getMethod("getStateDefinition").invoke(block);
                Collection<?> states = (Collection<?>) definition.getClass().getMethod("getPossibleStates").invoke(definition);
                for (Object state : states) {
                    idMapperAdd.invoke(blockStateRegistry, state);
                    initCache.invoke(state);
                }
            } catch (InvocationTargetException e) {
                Throwable cause = e.getCause() == null ? e : e.getCause();
                throw new IllegalStateException("досчёт состояний блока не удался: " + cause, cause);
            } catch (ReflectiveOperationException e) {
                throw new IllegalStateException("досчёт состояний блока не удался: " + e, e);
            }
        }

        void freeze() throws ReflectiveOperationException {
            freeze.invoke(null);
        }
    }
}
