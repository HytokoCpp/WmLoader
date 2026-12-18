// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.registry;

import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import net.wmloader.profile.Json;
import net.wmloader.runtime.WmLog;

/**
 * Контент из данных: {@code content.json} рядом с конфигом загрузчика объявляет блоки и предметы,
 * которые надо зарегистрировать в игре. Объекты {@code Block}/{@code Item}/{@code BlockItem}
 * создаются отражением — {@code java/**} не зависит от jar игры на этапе компиляции, поэтому
 * новая версия Minecraft остаётся вопросом профиля, а не пересборки.
 *
 * <pre>
 * {
 *   "blocks": [{ "id": "wmexample:glow_cube", "hardness": 1.5 }],
 *   "items":  [{ "id": "wmexample:glow_dust", "stack": 64 }],
 *   "blockItems": ["wmexample:glow_cube"]
 * }
 * </pre>
 *
 * {@code blockItems} по умолчанию включает все объявленные блоки: без предмета блок не выдашь
 * и не увидишь в креативе.
 */
public final class JsonContent implements RegistryBridge.ModContent {

    private final Path file;

    public JsonContent(Path file) {
        this.file = file;
    }

    public Path file() {
        return file;
    }

    @Override
    public void declare(RegistryBridge.Registrar registrar) {
        if (!Files.isRegularFile(file)) {
            WmLog.warn("контент не объявлен: нет файла " + file);
            return;
        }
        Mc mc;
        try {
            mc = new Mc();
            Map<String, Object> root = Json.parseObject(Files.readString(file, StandardCharsets.UTF_8));

            List<String> blockIds = new ArrayList<>();
            if (root.get("blocks") != null) {
                for (Object raw : Json.asList(root.get("blocks"))) {
                    Map<String, Object> block = Json.asMap(raw);
                    String id = Json.asString(block.get("id"));
                    double hardness = block.get("hardness") == null ? 1.5 : ((Number) block.get("hardness")).doubleValue();
                    registrar.registerBlock(id, mc.newBlock(id, (float) hardness));
                    blockIds.add(id);
                }
            }

            List<String> blockItemIds = new ArrayList<>();
            if (root.get("blockItems") == null) {
                blockItemIds.addAll(blockIds);
            } else {
                for (Object raw : Json.asList(root.get("blockItems"))) {
                    blockItemIds.add(Json.asString(raw));
                }
            }

            if (root.get("items") != null) {
                for (Object raw : Json.asList(root.get("items"))) {
                    Map<String, Object> item = Json.asMap(raw);
                    String id = Json.asString(item.get("id"));
                    int stack = item.get("stack") == null ? 64 : ((Number) item.get("stack")).intValue();
                    registrar.registerItem(id, mc.newItem(id, stack));
                }
            }

            for (String blockId : blockItemIds) {
                registrar.registerItem(blockId, mc.newBlockItem(blockId));
            }
        } catch (java.io.IOException | ReflectiveOperationException | RuntimeException e) {
            WmLog.error("контент из " + file + " не объявлен: " + e, e);
        }
    }

    /** Отражение по классам игры: единственное место с именами Minecraft в этом файле. */
    private static final class Mc {

        private final Class<?> resourceKey;
        private final Class<?> identifier;
        private final Object blockRegistryKey;
        private final Object itemRegistryKey;
        private final Class<?> blockProperties;
        private final Class<?> itemProperties;
        private final Class<?> blockClass;
        private final Class<?> itemClass;
        private final Class<?> blockItemClass;
        private final Method createKey;

        Mc() throws ReflectiveOperationException {
            resourceKey = Class.forName("net.minecraft.resources.ResourceKey");
            identifier = Class.forName("net.minecraft.resources.Identifier");
            Class<?> registries = Class.forName("net.minecraft.core.registries.Registries");
            blockRegistryKey = registries.getField("BLOCK").get(null);
            itemRegistryKey = registries.getField("ITEM").get(null);
            blockProperties = Class.forName("net.minecraft.world.level.block.state.BlockBehaviour$Properties");
            itemProperties = Class.forName("net.minecraft.world.item.Item$Properties");
            blockClass = Class.forName("net.minecraft.world.level.block.Block");
            itemClass = Class.forName("net.minecraft.world.item.Item");
            blockItemClass = Class.forName("net.minecraft.world.item.BlockItem");
            createKey = resourceKey.getMethod("create", resourceKey, identifier);
        }

        private Object key(Object registryKey, String id) throws ReflectiveOperationException {
            Object parsed = identifier.getMethod("parse", String.class).invoke(null, id);
            return createKey.invoke(null, registryKey, parsed);
        }

        Object newBlock(String id, float hardness) throws ReflectiveOperationException {
            Object key = key(blockRegistryKey, id);
            Object properties = blockProperties.getMethod("of").invoke(null);
            blockProperties.getMethod("setId", resourceKey).invoke(properties, key);
            blockProperties.getMethod("strength", float.class).invoke(properties, hardness);
            return blockClass.getConstructor(blockProperties).newInstance(properties);
        }

        Object newItem(String id, int stack) throws ReflectiveOperationException {
            Object key = key(itemRegistryKey, id);
            Object properties = itemProperties.getConstructor().newInstance();
            itemProperties.getMethod("setId", resourceKey).invoke(properties, key);
            itemProperties.getMethod("stacksTo", int.class).invoke(properties, stack);
            return itemClass.getConstructor(itemProperties).newInstance(properties);
        }

        Object newBlockItem(String id) throws ReflectiveOperationException {
            Object block = BuiltInLookup.block(id);
            if (block == null) {
                throw new IllegalStateException("blockItem для незарегистрированного блока " + id);
            }
            Object key = key(itemRegistryKey, id);
            Object properties = itemProperties.getConstructor().newInstance();
            itemProperties.getMethod("setId", resourceKey).invoke(properties, key);
            return blockItemClass.getConstructor(blockClass, itemProperties).newInstance(block, properties);
        }
    }

    /** Доступ к уже зарегистрированным записям (после {@code registerBlock}). */
    static final class BuiltInLookup {

        private BuiltInLookup() {
        }

        static Object block(String id) {
            return RegistryBridge.registeredValue("block", id);
        }
    }
}
