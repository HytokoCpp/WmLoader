// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.registry;

import java.lang.reflect.Method;
import java.util.Collection;
import java.util.List;
import net.wmloader.runtime.WmLog;

/**
 * Креатив: после {@code CreativeModeTab.buildContents} в живую коллекцию вкладки
 * ({@code getDisplayItems()}) добавляются предметы зарегистрированного контента.
 *
 * Вкладка выбирается по типу предмета: {@code BlockItem} → «Строительные блоки», остальное →
 * «Ингредиенты». Это соответствует поведению ванильных модов и не требует правок генераторов
 * вкладок: {@code displayItems} — изменяемая коллекция, а не снапшот.
 */
public final class CreativeTabBridge {

    private static final int BUILDING_BLOCKS = 0;
    private static final int INGREDIENTS = 1;

    private CreativeTabBridge() {
    }

    /** Вызывается из {@code Hooks.exitThis} маршрута {@code creative.tab-build}. */
    public static void onTabBuilt(Object tab) {
        if (tab == null) {
            return;
        }
        try {
            Mc mc = Mc.load();
            int role = mc.roleOf(tab);
            if (role < 0) {
                return;
            }
            Collection<Object> display = mc.displayItems(tab);
            int added = 0;
            for (Object item : RegistryBridge.contentItems()) {
                int itemRole = mc.isBlockItem(item) ? BUILDING_BLOCKS : INGREDIENTS;
                if (itemRole != role) {
                    continue;
                }
                Object stack = mc.newItemStack(item);
                if (display.add(stack)) {
                    added++;
                }
            }
            if (added > 0 || mc.isSearchTab(tab)) {
                WmLog.info("креатив: во вкладку '" + mc.tabName(tab) + "' добавлено " + added
                        + " предметов контента");
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            Throwable cause = e;
            while (cause.getCause() != null) {
                cause = cause.getCause();
            }
            WmLog.error("креатив: добавление контента не удалось: " + cause, e);
        }
    }

    /** Отражение по классам игры — по тем же причинам, что и в {@link RegistryBridge}. */
    private static final class Mc {

        private final Object buildingTab;
        private final Object ingredientsTab;
        private final Object searchTab;
        private final Class<?> blockItemClass;
        private final Class<?> itemStackClass;
        private final Method getDisplayItems;
        private final Method getDisplayName;

        private Mc(
                Object buildingTab,
                Object ingredientsTab,
                Object searchTab,
                Class<?> blockItemClass,
                Class<?> itemStackClass,
                Method getDisplayItems,
                Method getDisplayName) {
            this.buildingTab = buildingTab;
            this.ingredientsTab = ingredientsTab;
            this.searchTab = searchTab;
            this.blockItemClass = blockItemClass;
            this.itemStackClass = itemStackClass;
            this.getDisplayItems = getDisplayItems;
            this.getDisplayName = getDisplayName;
        }

        private static Mc cached;

        static Mc load() throws ReflectiveOperationException {
            if (cached != null) {
                return cached;
            }
            Class<?> tabs = Class.forName("net.minecraft.world.item.CreativeModeTabs");
            Class<?> registry = Class.forName("net.minecraft.core.registries.BuiltInRegistries");
            Class<?> tabClass = Class.forName("net.minecraft.world.item.CreativeModeTab");
            Object tabRegistry = registry.getField("CREATIVE_MODE_TAB").get(null);
            Method getValue = tabRegistry.getClass()
                    .getMethod("getValue", Class.forName("net.minecraft.resources.ResourceKey"));

            Object buildingKey = field(tabs, "BUILDING_BLOCKS");
            Object ingredientsKey = field(tabs, "INGREDIENTS");
            Object building = getValue.invoke(tabRegistry, buildingKey);
            Object ingredients = getValue.invoke(tabRegistry, ingredientsKey);
            Object search = tabs.getMethod("searchTab").invoke(null);

            cached = new Mc(
                    building,
                    ingredients,
                    search,
                    Class.forName("net.minecraft.world.item.BlockItem"),
                    Class.forName("net.minecraft.world.item.ItemStack"),
                    tabClass.getMethod("getDisplayItems"),
                    tabClass.getMethod("getDisplayName"));
            return cached;
        }

        private static Object field(Class<?> type, String name) throws ReflectiveOperationException {
            var field = type.getDeclaredField(name);
            field.setAccessible(true);
            return field.get(null);
        }

        int roleOf(Object tab) {
            if (tab == buildingTab) {
                return BUILDING_BLOCKS;
            }
            if (tab == ingredientsTab) {
                return INGREDIENTS;
            }
            return -1;
        }

        boolean isSearchTab(Object tab) {
            return tab == searchTab;
        }

        boolean isBlockItem(Object item) {
            return blockItemClass.isInstance(item);
        }

        @SuppressWarnings("unchecked")
        Collection<Object> displayItems(Object tab) throws ReflectiveOperationException {
            return (Collection<Object>) getDisplayItems.invoke(tab);
        }

        Object newItemStack(Object item) throws ReflectiveOperationException {
            // ItemLike переехал в net.minecraft.world.level в 26.x — берём конструктор по форме,
            // а не по имени типа, чтобы версия не ломала креатив
            for (var constructor : itemStackClass.getConstructors()) {
                Class<?>[] parameters = constructor.getParameterTypes();
                if (parameters.length == 1 && parameters[0].isInstance(item)) {
                    return constructor.newInstance(item);
                }
            }
            throw new IllegalStateException("у ItemStack нет конструктора от " + item.getClass().getName());
        }

        String tabName(Object tab) {
            try {
                Object component = getDisplayName.invoke(tab);
                return String.valueOf(component);
            } catch (ReflectiveOperationException e) {
                return "?";
            }
        }
    }

    /**
     * Проверка «контент пригоден для креатива» из живого клиента: собирает {@code ItemStack}
     * для каждого зарегистрированного предмета. В headless-bootstrap это невозможно
     * («Components not bound yet»), поэтому вызывается из тика, когда компоненты уже связаны.
     */
    public static boolean smokeCheck() {
        try {
            Mc mc = Mc.load();
            int built = 0;
            StringBuilder failed = new StringBuilder();
            for (Object item : RegistryBridge.contentItems()) {
                try {
                    mc.newItemStack(item);
                    built++;
                } catch (ReflectiveOperationException | RuntimeException e) {
                    Throwable cause = e;
                    while (cause.getCause() != null) {
                        cause = cause.getCause();
                    }
                    failed.append(failed.length() == 0 ? "" : "; ").append(cause);
                }
            }
            if (failed.length() == 0) {
                if (built > 0) {
                    WmLog.info("креатив: ItemStack собирается для " + built + " предметов контента");
                }
                return true;
            }
            WmLog.fine("креатив: ещё не готово (" + built + "/" + RegistryBridge.contentItems().size()
                    + "): " + failed);
            return false;
        } catch (ReflectiveOperationException | RuntimeException e) {
            WmLog.fine("креатив: проверка не удалась: " + e);
            return false;
        }
    }

    /**
     * Диагностика приёмки: строит содержимое вкладок для контента и пишет, что реально лежит
     * в живой коллекции. Вызывается из тика при {@code verifyCreative: true} в конфиге.
     */
    public static void verifyAndReport() {
        try {
            Mc mc = Mc.load();
            Object flags = Class.forName("net.minecraft.world.flag.FeatureFlags").getField("VANILLA_SET").get(null);
            Object provider = Class.forName("net.minecraft.core.RegistryAccess").getField("EMPTY").get(null);
            Class<?> paramsClass = Class.forName("net.minecraft.world.item.CreativeModeTab$ItemDisplayParameters");
            Object params = paramsClass.getConstructors()[0].newInstance(flags, true, provider);
            java.lang.reflect.Method build = Class.forName("net.minecraft.world.item.CreativeModeTab")
                    .getMethod("buildContents", paramsClass);

            for (Object tab : new Object[] {mc.buildingTab, mc.ingredientsTab}) {
                build.invoke(tab, params);
                Collection<Object> display = mc.displayItems(tab);
                int contentFound = 0;
                StringBuilder ids = new StringBuilder();
                for (Object stack : display) {
                    Object item = stack.getClass().getMethod("getItem").invoke(stack);
                    if (RegistryBridge.contentItems().contains(item)) {
                        contentFound++;
                        ids.append(ids.length() == 0 ? "" : ", ").append(String.valueOf(item));
                    }
                }
                WmLog.info("креатив-приёмка: вкладка '" + mc.tabName(tab) + "' содержит " + display.size()
                        + " стаков, из них контента " + contentFound
                        + (ids.length() == 0 ? "" : " [" + ids + "]"));
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            Throwable cause = e;
            while (cause.getCause() != null) {
                cause = cause.getCause();
            }
            WmLog.error("креатив-приёмка не выполнена: " + cause);
        }
    }

    /** Для тестов и лога: сколько предметов контента вообще зарегистрировано. */
    public static List<Object> items() {
        return RegistryBridge.contentItems();
    }
}
