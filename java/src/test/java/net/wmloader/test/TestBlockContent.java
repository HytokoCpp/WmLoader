// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import net.wmloader.registry.RegistryBridge;

/**
 * Тестовый поставщик контента: создаёт блок и предмет отражением, чтобы сам тест не зависел от
 * Minecraft на этапе компиляции (как и java/** — иначе «новая версия = новый JSON» ломается).
 */
public final class TestBlockContent implements RegistryBridge.ModContent {

    public static final String BLOCK_ID = "wmloader:test_block";
    public static final String ITEM_ID = "wmloader:test_item";
    /** Блок, зарегистрированный в обход моста (без досчёта id состояний) — контрольная ловушка. */
    public static final String RAW_BLOCK_ID = "wmloader:raw_block";
    public static Object rawBlock;

    @Override
    public void declare(RegistryBridge.Registrar registrar) {
        try {
            Class<?> blockClass = Class.forName("net.minecraft.world.level.block.Block");
            Class<?> blockProperties = Class.forName("net.minecraft.world.level.block.state.BlockBehaviour$Properties");
            Class<?> resourceKey = Class.forName("net.minecraft.resources.ResourceKey");
            Class<?> identifier = Class.forName("net.minecraft.resources.Identifier");
            Object blockRegistryKey = Class.forName("net.minecraft.core.registries.Registries")
                    .getField("BLOCK").get(null);
            Object id = identifier.getMethod("parse", String.class).invoke(null, BLOCK_ID);
            Object key = resourceKey.getMethod("create", resourceKey, identifier).invoke(null, blockRegistryKey, id);
            Object properties = blockProperties.getMethod("of").invoke(null);
            blockProperties.getMethod("setId", resourceKey).invoke(properties, key);
            Object block = blockClass.getConstructor(blockProperties).newInstance(properties);
            registrar.registerBlock(BLOCK_ID, block);

            Class<?> itemClass = Class.forName("net.minecraft.world.item.Item");
            Class<?> itemProperties = Class.forName("net.minecraft.world.item.Item$Properties");
            Object itemPropertyInstance = itemProperties.getConstructor().newInstance();
            Object itemRegistryKey = Class.forName("net.minecraft.core.registries.Registries")
                    .getField("ITEM").get(null);
            Object itemId = identifier.getMethod("parse", String.class).invoke(null, ITEM_ID);
            Object itemKey = resourceKey.getMethod("create", resourceKey, identifier)
                    .invoke(null, itemRegistryKey, itemId);
            itemProperties.getMethod("setId", resourceKey).invoke(itemPropertyInstance, itemKey);
            Object item = itemClass.getConstructor(itemProperties).newInstance(itemPropertyInstance);
            registrar.registerItem(ITEM_ID, item);

            // второй блок — «сырая» регистрация: мимо RegistryBridge, без досчёта состояний
            Object rawId = identifier.getMethod("parse", String.class).invoke(null, RAW_BLOCK_ID);
            Object rawKey = resourceKey.getMethod("create", resourceKey, identifier)
                    .invoke(null, blockRegistryKey, rawId);
            Object rawProps = blockProperties.getMethod("of").invoke(null);
            blockProperties.getMethod("setId", resourceKey).invoke(rawProps, rawKey);
            rawBlock = blockClass.getConstructor(blockProperties).newInstance(rawProps);
            Class<?> writable = Class.forName("net.minecraft.core.WritableRegistry");
            Class<?> registrationInfo = Class.forName("net.minecraft.core.RegistrationInfo");
            Class<?> builtIn = Class.forName("net.minecraft.core.registries.BuiltInRegistries");
            Object blockRegistry = builtIn.getField("BLOCK").get(null);
            writable.getMethod("register", resourceKey, Object.class, registrationInfo)
                    .invoke(blockRegistry, rawKey, rawBlock, registrationInfo.getField("BUILT_IN").get(null));
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException("тестовый контент не создан: " + e, e);
        }
    }
}
