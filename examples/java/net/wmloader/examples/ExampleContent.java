// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

package net.wmloader.examples;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import net.wmloader.registry.RegistryBridge;

/**
 * Контент примера: один блок и один предмет.
 *
 * <p>Регистрация контента живёт на стороне Java: объекты Minecraft создаются отражением,
 * потому что {@code java/**} не зависит от jar игры на этапе компиляции — иначе «новая
 * версия = новый JSON-профиль» превратилось бы в «новая версия = пересборка загрузчика».
 *
 * <p>Класс указывается в конфиге загрузчика:
 *
 * <pre>
 * "contentProviders": ["net.wmloader.examples.ExampleContent"]
 * </pre>
 *
 * <p>Игровая логика мода (события, состояние) — в моде на WrkMine ({@code examples/mod}):
 * блок и предмет здесь только объявляются, ведёт их игра.
 */
public final class ExampleContent implements RegistryBridge.ModContent {

    public static final String BLOCK_ID = "wmexample:glow_cube";
    public static final String ITEM_ID = "wmexample:glow_dust";

    @Override
    public void declare(RegistryBridge.Registrar registrar) {
        registrar.registerBlock(BLOCK_ID, block(BLOCK_ID));
        registrar.registerItem(ITEM_ID, item(ITEM_ID));
    }

    /** Block с ресурс-ключом {@code id}: Properties.of() → setId(key) → new Block(properties). */
    private static Object block(String id) {
        try {
            Class<?> identifierClass = Class.forName("net.minecraft.resources.Identifier");
            Class<?> keyClass = Class.forName("net.minecraft.resources.ResourceKey");
            Class<?> propertiesClass =
                    Class.forName("net.minecraft.world.level.block.state.BlockBehaviour$Properties");
            Object registryKey =
                    Class.forName("net.minecraft.core.registries.Registries").getField("BLOCK").get(null);

            Object identifier = identifierClass.getMethod("parse", String.class).invoke(null, id);
            Object key = keyClass.getMethod("create", keyClass, identifierClass)
                    .invoke(null, registryKey, identifier);
            Object properties = propertiesClass.getMethod("of").invoke(null);
            propertiesClass.getMethod("setId", keyClass).invoke(properties, key);
            return Class.forName("net.minecraft.world.level.block.Block")
                    .getConstructor(propertiesClass)
                    .newInstance(properties);
        } catch (ReflectiveOperationException error) {
            throw new IllegalStateException("блок " + id + " не создан", error);
        }
    }

    /** Item с ресурс-ключом {@code id}: Properties() → setId(key) → new Item(properties). */
    private static Object item(String id) {
        try {
            Class<?> identifierClass = Class.forName("net.minecraft.resources.Identifier");
            Class<?> keyClass = Class.forName("net.minecraft.resources.ResourceKey");
            Class<?> propertiesClass = Class.forName("net.minecraft.world.item.Item$Properties");
            Object registryKey =
                    Class.forName("net.minecraft.core.registries.Registries").getField("ITEM").get(null);

            Object identifier = identifierClass.getMethod("parse", String.class).invoke(null, id);
            Object key = keyClass.getMethod("create", keyClass, identifierClass)
                    .invoke(null, registryKey, identifier);
            Object properties = propertiesClass.getConstructor().newInstance();
            propertiesClass.getMethod("setId", keyClass).invoke(properties, key);
            return Class.forName("net.minecraft.world.item.Item")
                    .getConstructor(propertiesClass)
                    .newInstance(properties);
        } catch (ReflectiveOperationException error) {
            throw new IllegalStateException("предмет " + id + " не создан", error);
        }
    }
}
