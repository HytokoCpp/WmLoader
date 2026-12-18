// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.examples.lantern;

import net.wmloader.registry.RegistryBridge;

/**
 * Контент фонаря: блок {@code wmflag:lantern_block} и предмет {@code wmflag:lantern_dust}.
 *
 * <p>Регистрация — на стороне Java: {@code Block}/{@code Item} создаются отражением по классам
 * игры, потому что {@code java/**} не зависит от jar Minecraft на этапе компиляции. Предмет
 * попадает в творческую вкладку через {@code CreativeTabBridge}, поэтому его можно взять в игре
 * без крафта.
 *
 * <p>Включается в конфиге загрузчика:
 *
 * <pre>
 * "contentProviders": ["net.wmloader.examples.lantern.LanternContent"]
 * </pre>
 *
 * <p>Логика фонаря — в моде на WrkMine ({@code examples/flagship/mod}): здесь только контент.
 */
public final class LanternContent implements RegistryBridge.ModContent {

    public static final String BLOCK_ID = "wmflag:lantern_block";
    public static final String ITEM_ID = "wmflag:lantern_dust";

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
