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
    private static final java.util.Map<String, Object> values = new java.util.LinkedHashMap<>();
    private static final List<Object> contentItems = new ArrayList<>();
    private static volatile boolean degraded;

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
    private static volatile List<ModContent> installed = List.of();

    /** Контент, объявленный при старте: используется и основным путём, и fallback-подменой. */
    public static void install(List<ModContent> content) {
        installed = List.copyOf(content);
    }

    /** Регистрация всего установленного контента. Идемпотентна. */
    public static int run() {
        return run(installed);
    }

    public static int run(Path home, List<ModContent> content) {
        return run(content);
    }

    public static int run(List<ModContent> content) {
        if (!RAN.compareAndSet(false, true)) {
            WmLog.warn("RegistryBridge: повторный вызов проигнорирован");
            return 0;
        }
        if (content == null || content.isEmpty()) {
            WmLog.info("RegistryBridge: контента нет (contentProviders пуст, content.json отсутствует)");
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
                values.put("block" + id, block);
                mc.addStates(block);
                mc.verifyStates(id, block);
            }

            @Override
            public void registerItem(String id, Object item) {
                mc.register(mc.itemRegistry, mc.itemKey, id, item, "item");
                values.put("item" + id, item);
                contentItems.add(item);
            }
        };

        for (ModContent provider : content) {
            try {
                provider.declare(registrar);
                WmLog.info("RegistryBridge: контент " + provider.getClass().getName() + " объявлен");
            } catch (RuntimeException e) {
                WmLog.error("RegistryBridge: поставщик " + provider.getClass().getName()
                        + " не отработал: " + e, e);
            }
        }

        WmLog.info("RegistryBridge: зарегистрировано " + registered.size() + " записей " + registered);
        return registered.size();
    }

    /** Хендлер fallback-подмены {@code freeze()} внутри {@code bootStrap}: регистрируем и замораживаем. */
    public static void runForBootstrap() {
        try {
            run();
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

    /** Зарегистрированный объект по виду и id (нужен контент-провайдерам и креативу). */
    public static Object registeredValue(String kind, String id) {
        return values.get(kind + id);
    }

    /** Все зарегистрированные предметы — их добавляет CreativeTabBridge во вкладки. */
    public static List<Object> contentItems() {
        return List.copyOf(contentItems);
    }

    /**
     * Аудит всех состояний зарегистрированных блоков. Возвращает число состояний без id:
     * ненулевое значение означает, что такие блоки станут воздухом в мире.
     */
    public static int auditStates() {
        if (values.isEmpty()) {
            return 0;
        }
        int broken = 0;
        try {
            Mc mc = Mc.load();
            for (java.util.Map.Entry<String, Object> entry : values.entrySet()) {
                if (!entry.getKey().startsWith("block")) {
                    continue;
                }
                Object definition = entry.getValue().getClass().getMethod("getStateDefinition").invoke(entry.getValue());
                Collection<?> states =
                        (Collection<?>) definition.getClass().getMethod("getPossibleStates").invoke(definition);
                for (Object state : states) {
                    Object mapped = mc.idMapperGetId.invoke(mc.blockStateRegistry, state);
                    if (((Number) mapped).intValue() < 0) {
                        broken++;
                    }
                }
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            WmLog.error("аудит состояний не выполнен: " + e, e);
            return -1;
        }
        if (broken > 0) {
            degraded = true;
            WmLog.error("аудит: " + broken + " состояний без id — блоки с ними станут воздухом");
        } else {
            WmLog.info("аудит: все состояния зарегистрированных блоков имеют id");
        }
        return broken;
    }

    /** true, если хотя бы одно состояние блока осталось без id (блок стал бы воздухом). */
    public static boolean degraded() {
        return degraded;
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
        final Method idMapperGetId;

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
                Method idMapperGetId,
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
            this.idMapperGetId = idMapperGetId;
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
            Method idMapperGetId = idMapper.getMethod("getId", Object.class);
            idMapperGetId.setAccessible(true);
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
                    resourceKeyCreate, identifierParse, blockStateRegistry, idMapperAdd, idMapperGetId, initCache, freeze);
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

        /**
         * Проверка id состояний — превращает тихую деградацию в громкую: без досчёта
         * {@code Block.getId(state)} вернёт 0, то есть воздух, и блок «исчезнет» из мира.
         */
        void verifyStates(String id, Object block) {
            try {
                Object definition = block.getClass().getMethod("getStateDefinition").invoke(block);
                Collection<?> states = (Collection<?>) definition.getClass().getMethod("getPossibleStates").invoke(definition);
                int broken = 0;
                for (Object state : states) {
                    Object mapped = idMapperGetId.invoke(blockStateRegistry, state);
                    if (((Number) mapped).intValue() < 0) {
                        broken++;
                    }
                }
                if (broken > 0) {
                    degraded = true;
                    WmLog.error("блок " + id + ": " + broken + " из " + states.size()
                            + " состояний без id — в мире он станет воздухом (BLOCK_STATE_REGISTRY не досчитан)");
                } else {
                    WmLog.info("блок " + id + ": состояний " + states.size() + ", все с id");
                }
            } catch (ReflectiveOperationException e) {
                degraded = true;
                WmLog.error("блок " + id + ": проверка id состояний не удалась: " + e, e);
            }
        }

        void freeze() throws ReflectiveOperationException {
            freeze.invoke(null);
        }
    }
}
