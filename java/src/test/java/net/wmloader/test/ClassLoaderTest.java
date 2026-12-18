// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Path;
import java.util.Set;
import net.wmloader.bootstrap.TransformClassLoader;

/** Режим B: классы игры обязаны грузиться нашим загрузчиком, а библиотеки — оставаться в parent. */
public final class ClassLoaderTest {

    public static void main(String[] args) throws Exception {
        TestSupport.requireGame("ClassLoaderTest");
        Path jar = TestSupport.referenceJar();
        Set<String> owned = TransformClassLoader.ownedPackages(jar);

        TestSupport.check(owned.contains("net.minecraft.client"), "пакет net.minecraft.client взят в индекс");
        TestSupport.check(owned.contains("com.mojang.blaze3d.platform"), "com.mojang.blaze3d — код игры, в индексе");
        TestSupport.check(!owned.contains("com.mojang.authlib"), "com.mojang.authlib — библиотека, не в индексе");
        TestSupport.check(!owned.contains("org.lwjgl"), "org.lwjgl не в индексе");

        try (TransformClassLoader loader = new TransformClassLoader(
                new java.net.URL[] {jar.toUri().toURL()},
                ClassLoader.getSystemClassLoader(),
                owned,
                null)) {

            Class<?> shared = loader.loadClass("net.minecraft.SharedConstants");
            TestSupport.checkEquals(loader, shared.getClassLoader(), "класс игры определён нашим загрузчиком");

            Class<?> minecraft = loader.loadClass("net.minecraft.client.Minecraft");
            TestSupport.checkEquals(loader, minecraft.getClassLoader(), "второй класс игры тоже наш");

            Class<?> asm = loader.loadClass("org.objectweb.asm.ClassReader");
            TestSupport.checkEquals(ClassLoader.getSystemClassLoader(), asm.getClassLoader(),
                    "библиотека (ASM) осталась у parent, а не утянута в наш загрузчик");
        }
        System.exit(TestSupport.finish("ClassLoaderTest"));
    }
}
