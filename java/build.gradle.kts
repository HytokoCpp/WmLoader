// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
//
// Сборка Java-части WmLoader: ядро (wmloader.jar) и агент (wmloader-agent.jar).
// ASM берётся локально из ../third_party/asm (офлайн); если каталога нет — из Maven Central.
// Сборка должна работать без сети при наличии third_party/asm.

import groovy.json.JsonSlurper
import java.util.zip.CRC32
import java.util.zip.ZipFile

plugins {
    java
}

group = "org.wmloader"
version = "1.0.0"

val asmVersion = "9.11.1"
val asmDir = layout.projectDirectory.dir("../third_party/asm").asFile
val hasLocalAsm = asmDir.isDirectory && (asmDir.listFiles()?.any { it.name.endsWith(".jar") } == true)

java {
    toolchain {
        languageVersion = JavaLanguageVersion.of(25)
    }
}

repositories {
    if (!hasLocalAsm) {
        mavenCentral()
    }
}

dependencies {
    if (hasLocalAsm) {
        implementation(fileTree(asmDir) { include("*.jar") })
    } else {
        implementation("org.ow2.asm:asm:$asmVersion")
        implementation("org.ow2.asm:asm-tree:$asmVersion")
        implementation("org.ow2.asm:asm-commons:$asmVersion")
        implementation("org.ow2.asm:asm-util:$asmVersion")
        implementation("org.ow2.asm:asm-analysis:$asmVersion")
    }
}

// Инструмент шейдера (перенос ASM в net.wmloader.shaded.asm) — отдельный сорсет.
val buildTools: SourceSet by sourceSets.creating {
    java.srcDir("build-tools")
}

dependencies {
    // шейдеру нужен ASM на этапе сборки: тот же локальный комплект, что и у ядра
    if (hasLocalAsm) {
        add("buildToolsImplementation", fileTree(asmDir) { include("*.jar") })
    } else {
        add("buildToolsImplementation", "org.ow2.asm:asm:$asmVersion")
        add("buildToolsImplementation", "org.ow2.asm:asm-tree:$asmVersion")
        add("buildToolsImplementation", "org.ow2.asm:asm-commons:$asmVersion")
    }
}

tasks.withType<JavaCompile>().configureEach {
    options.encoding = "UTF-8"
    options.release = 25
    options.compilerArgs.addAll(listOf("-Xlint:all,-restricted"))
}

val jar by tasks.existing(Jar::class) {
    archiveFileName = "wmloader.jar"
    manifest {
        attributes(
            "Implementation-Title" to "WmLoader",
            "Implementation-Version" to project.version,
        )
    }
}

val shade = tasks.register<JavaExec>("shade") {
    description = "Переносит ASM и классы ядра в net.wmloader.shaded.asm"
    dependsOn(buildTools.classesTaskName, tasks.named("classes"))
    classpath = buildTools.runtimeClasspath
    mainClass = "Shade"
    val outDir = layout.buildDirectory.dir("agent")
    inputs.dir(layout.buildDirectory.dir("classes/java/main"))
    inputs.files(asmDir.listFiles()?.toList() ?: emptyList<File>())
    outputs.dir(outDir)
    doFirst { outDir.get().asFile.deleteRecursively() }
    doFirst {
        val jars = asmDir.listFiles()?.filter { it.name.endsWith(".jar") }?.map { it.absolutePath } ?: emptyList()
        args = listOf(
            outDir.get().asFile.absolutePath,
            layout.buildDirectory.dir("classes/java/main").get().asFile.absolutePath,
        ) + jars
    }
}

val agentJar = tasks.register<Jar>("agentJar") {
    description = "Самодостаточный агент: ядро + релоцированный ASM"
    dependsOn(shade)
    archiveFileName = "wmloader-agent.jar"
    from(layout.buildDirectory.dir("agent"))
    manifest {
        attributes(
            "Premain-Class" to "net.wmloader.bootstrap.WmPremain",
            "Agent-Class" to "net.wmloader.bootstrap.WmPremain",
            "Can-Retransform-Classes" to "true",
            "Main-Class" to "net.wmloader.bootstrap.WmBootstrap",
            "Implementation-Title" to "WmLoader",
            "Implementation-Version" to project.version,
        )
    }
}

// ── тесты ────────────────────────────────────────────────────────────────
// Обычный `test` не трогает игру: тесты — обычные main(), запускаются через JavaExec.
// `testGame` — то, что требует jar игры, компилятора WrkMine или libwmloader.dylib.

val referenceJar = providers.systemProperty("wm.jar")
    .orElse(providers.environmentVariable("WM_REFERENCE_JAR"))

tasks.register<JavaExec>("testFast") {
    group = "verification"
    description = "Быстрые тесты без jar игры"
    dependsOn(tasks.named("testClasses"))
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass = "net.wmloader.test.FastTests"
    val nativeLib = providers.gradleProperty("native").orNull
        ?: System.getProperty("wmloader.native")
        ?: "../build-native/libwmloader.dylib"
    systemProperty("wmloader.native", nativeLib)
    providers.gradleProperty("game.jar").orNull?.let { systemProperty("wm.game.jar", it) }
    if (referenceJar.isPresent) {
        systemProperty("wm.game.jar", referenceJar.get())
    }
    if (providers.gradleProperty("wmlo.modified").orNull?.toBoolean() == true) {
        systemProperty("wmlo.modified", "true")
    }
    jvmArgs("--enable-native-access=ALL-UNNAMED")
    doFirst {
        logger.lifecycle("тесты: jar=${referenceJar.orNull ?: "(по умолчанию из TestSupport)"}, ядро=$nativeLib")
    }

}

tasks.register<JavaExec>("testGame") {
    group = "verification"
    description = "Тесты с настоящим jar игры / ядром / компилятором (нужен эталонный client.jar)"
    dependsOn(tasks.named("testClasses"))
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass = "net.wmloader.test.GameTests"
    val nativeLib = providers.gradleProperty("native").orNull
        ?: System.getProperty("wmloader.native")
        ?: "../build-native/libwmloader.dylib"
    systemProperty("wmloader.native", nativeLib)
    providers.gradleProperty("game.jar").orNull?.let { systemProperty("wm.game.jar", it) }
    if (referenceJar.isPresent) {
        systemProperty("wm.game.jar", referenceJar.get())
    }
    if (providers.gradleProperty("wmlo.modified").orNull?.toBoolean() == true) {
        systemProperty("wmlo.modified", "true")
    }
    jvmArgs("--enable-native-access=ALL-UNNAMED")
    doFirst {
        logger.lifecycle("тесты: jar=${referenceJar.orNull ?: "(по умолчанию из TestSupport)"}, ядро=$nativeLib")
    }

}

// `test` остаётся валидной точкой входа Gradle, но реально запускает быстрый набор.
tasks.named("test") { enabled = false }
tasks.named("check") { dependsOn("testFast") }

// ── запуск игры ──────────────────────────────────────────────────────────
// Класспуть и JVM-аргументы берутся из version json установленного Minecraft.
// Параметры: -PgameDir=… -Pversion=26.3-mcp|-Pversion=26.3 -Pmods=… -PrunDir=…

fun jsonMap(file: File): Map<String, Any?> = JsonSlurper().parse(file) as Map<String, Any?>

/**
 * Официальная ванильная установка: каталог проекта `runtime/<id>/` (json + jar + libraries).
 * Установку готовит поток сборки; мы её только читаем. Чужие/модифицированные клиенты
 * подключаются явно (-PminecraftHome=… / -Pversion=26.3-mcp) и с предупреждением в лог.
 */
fun officialInstall(version: String): File? {
    val dir = file(providers.gradleProperty("runtimeDir").orNull ?: "runtime").resolve(version)
    val json = File(dir, "$version.json")
    val jar = dir.listFiles { f -> f.isFile && f.name.endsWith(".jar") }?.firstOrNull()
    return if (json.isFile && jar != null) dir else null
}

fun launcherHome(): File? {
    providers.gradleProperty("minecraftHome").orNull?.let { return file(it) }
    return null
}

data class Launch(val mainClass: String, val classpath: List<File>, val jvmArgs: List<String>, val note: String)

/** Собирает mainClass, classpath и ванильные JVM-аргументы по version json. */
fun launchFor(version: String): Launch {
    val official = officialInstall(version)
    val home: File
    val note: String
    if (official != null) {
        home = official
        note = "официальная установка проекта: ${official.absolutePath}"
    } else if (launcherHome() != null) {
        home = launcherHome()!!
        note = "внимание: используется установка лаунчера ${home.absolutePath}; " +
            "если это модифицированный клиент (26.3-mcp, HytoCraft), загрузчик работает не с ванилью"
    } else {
        throw GradleException(
            "нет официальной установки runtime/$version (нужны $version.json, jar и libraries). " +
                "Её скачивает поток сборки; ручной вариант: положить json+jar+libraries в runtime/$version " +
                "или указать -PminecraftHome=<каталог .minecraft>. Модифицированные клиенты " +
                "подключаются явно через -Pversion=26.3-mcp."
        )
    }
    if (version.contains("-mcp") || version.contains("HytoCraft")) {
        logger.warn("WmLoader: -Pversion=$version — это НЕ ванильный клиент Minecraft, прогон на нём не приёмка")
    }
    logger.lifecycle("WmLoader: клиент — $note")

    val versionDir = if (home.name == version) home else File(home, "versions/$version")
    val versionJson = if (home.name == version) File(home, "$version.json") else File(versionDir, "$version.json")
    val clientJar = if (home.name == version) {
        home.listFiles { f -> f.isFile && f.name.endsWith(".jar") }?.firstOrNull()
    } else {
        versionDir.listFiles { f -> f.isFile && f.name.endsWith(".jar") }?.firstOrNull()
    }
    if (!versionJson.isFile) {
        throw GradleException("нет $versionJson — версия $version не установлена")
    }
    if (clientJar == null) {
        throw GradleException("нет jar версии $version в $versionDir")
    }
    val root = jsonMap(versionJson)
    val librariesDir = if (home.name == version) File(home, "libraries") else File(home, "libraries")
    val artifacts = mutableListOf<File>()
    @Suppress("UNCHECKED_CAST")
    for (library in (root["libraries"] as List<Map<String, Any?>>)) {
        val downloads = library["downloads"] as? Map<*, *> ?: continue
        val artifact = downloads["artifact"] as? Map<*, *> ?: continue
        val path = artifact["path"] as? String ?: continue
        val jar = File(librariesDir, path)
        if (jar.isFile) {
            artifacts += jar
        }
    }
    val jvmArgs = mutableListOf<String>()

    @Suppress("UNCHECKED_CAST")
    fun collect(node: Any?) {
        when (node) {
            is String -> jvmArgs += node
            is List<*> -> node.forEach { collect(it) }
            is Map<*, *> -> {
                val rules = node["rules"] as? List<Map<String, Any?>>
                val allowed = rules == null || rules.any { rule ->
                    val os = rule["os"] as? Map<*, *>
                    val name = os?.get("name") as? String
                    name == null || name == System.getProperty("os.name").lowercase().substringBefore(" ")
                }
                if (allowed) {
                    collect(node["value"])
                }
            }
        }
    }
    collect(root["arguments"])
    val gameJar = unwrapBundler(clientJar)
    return Launch(
        mainClass = root["mainClass"] as? String ?: "net.minecraft.client.main.Main",
        classpath = listOf(gameJar) + artifacts,
        jvmArgs = jvmArgs,
        note = note,
    )
}

/** CRC файла: кэш бандлера сверяем не только по размеру, иначе подменённый jar не пересоберётся. */
fun targetCrc(file: File): Long {
    val crc = CRC32()
    file.inputStream().use { input ->
        val buffer = ByteArray(64 * 1024)
        while (true) {
            val read = input.read(buffer)
            if (read < 0) break
            crc.update(buffer, 0, read)
        }
    }
    return crc.value
}

fun runDir(): File = file(providers.gradleProperty("runDir").orNull ?: "run")

/**
 * Официальный server.jar — бандлер: внутри лежит `versions/<id>/server-<id>.jar`, а в
 * `META-INF/versions.list` — его путь. На класспуте игры должен быть внутренний jar,
 * иначе не резолвится ни один класс. Клиентский jar обычно финальный, но проверяем оба.
 */
fun unwrapBundler(jar: File): File {
    val isBundler = ZipFile(jar).use { zip ->
        zip.getEntry("META-INF/versions.list") != null
    }
    if (!isBundler) return jar
    val cacheDir = layout.buildDirectory.dir("bundler/${jar.nameWithoutExtension}").get().asFile
    cacheDir.mkdirs()
    ZipFile(jar).use { zip ->
        val list = zip.getEntry("META-INF/versions.list")
        val line = zip.getInputStream(list).bufferedReader().readLines().first { it.isNotBlank() }
        // формат: <hash>\t<id>\t<путь внутри бандлера>
        val inner = line.split("\t").last().trim()
        // в versions.list путь относительный (26.3/server-26.3.jar), а в архиве запись лежит
        // под META-INF/versions/…; старые бандлеры кладут ровно по указанному пути
        val candidates = listOf("META-INF/versions/$inner", inner)
        val found = candidates.firstNotNullOfOrNull { zip.getEntry(it) }
            ?: throw GradleException("в бандлере $jar нет ни ${candidates[0]}, ни ${candidates[1]}")
        val target = File(cacheDir, File(inner).name)
        if (!target.isFile || target.length() != found.size || targetCrc(target) != found.crc) {
            zip.getInputStream(found).use { input -> target.outputStream().use { input.copyTo(it) } }
            logger.lifecycle("WmLoader: бандлер распакован → ${target.absolutePath}")
        }
        return target
    }
}

/** Каталог assets: из официальной установки, из -Passets или (только чтение) из лаунчера. */
fun assetsDir(launch: Launch): File {
    providers.gradleProperty("assets").orNull?.let { return file(it) }
    val version = providers.gradleProperty("version").orNull ?: "26.3"
    officialInstall(version)?.let { dir ->
        val local = File(dir, "assets")
        if (local.isDirectory) return local
    }
    launcherHome()?.let { home ->
        val shared = File(home, "assets")
        if (shared.isDirectory) {
            logger.lifecycle("WmLoader: assets берутся из лаунчера только на чтение: ${shared.absolutePath}")
            return shared
        }
    }
    return File(officialInstall(version) ?: runDir(), "assets")
}

/**
 * Нативное ядро: -Pnative → WM_NATIVE_LIB → стандартные места сборки.
 * Не найдено — громкое сообщение до старта игры (и отказ при -PrequireNative=true),
 * а не тихая деградация «advice работает, события не уходят».
 */
fun nativeLibrary(): File? {
    providers.gradleProperty("native").orNull?.let { configured ->
        val candidate = file(configured)
        if (candidate.isFile) return candidate
        if (candidate.isDirectory) {
            candidate.walkTopDown().firstOrNull { it.name.startsWith("libwmloader.") }?.let { return it }
        }
        logger.warn("WmLoader: -Pnative=$configured не найден")
    }
    System.getenv("WM_NATIVE_LIB")?.takeIf { it.isNotBlank() }?.let {
        val candidate = file(it)
        if (candidate.isFile) return candidate
    }
    // порядок: официальная сборка CMake → прочие варианты → старый локальный каталог java/
    val roots = listOf("../build/native", "../build/*/native", "../build-native", "build-native")
    for (root in roots) {
        if (root.contains("*")) {
            // ../build/*/native — сборки по потокам (check-all, live, patch …)
            file("../build").listFiles()?.sortedBy { it.name }?.forEach { candidate ->
                val nested = File(candidate, "native")
                if (nested.isDirectory) {
                    nested.walkTopDown().firstOrNull { it.name.startsWith("libwmloader.") }?.let { return it }
                }
            }
            continue
        }
        val dir = file(root)
        if (!dir.isDirectory) continue
        dir.walkTopDown().firstOrNull { it.name.startsWith("libwmloader.") }?.let { return it }
    }
    return null
}

/** Проверка ядра перед стартом: сообщение (и отказ, если просили строгость). */
/** Прописывает абсолютный путь к ядру в wmloader.json: относительные пути путали агент. */
fun linkConfigNative(run: File, native: File) {
    val config = File(run, "wmloader.json")
    if (!config.isFile) return
    val text = config.readText()
    val updated = Regex("\"nativeLib\"\\s*:\\s*\"[^\"]*\"")
        .replace(text, "\"nativeLib\": \"${native.absolutePath.replace("\\", "\\\\")}\"")
    if (updated != text) config.writeText(updated)
}

fun requireNativeOrWarn(): File? {
    val found = nativeLibrary()
    if (found != null) {
        logger.lifecycle("WmLoader: нативное ядро — ${found.absolutePath}")
        return found
    }
    val message = "нативное ядро не найдено (искал -Pnative, WM_NATIVE_LIB, ../build/*/native, ../build-native). " +
        "Соберите его: cmake -G Ninja -S ../native -B ../build/native && cmake --build ../build/native. " +
        "Запуск продолжится в режиме проверки: advice работает, события в натив не уходят."
    if (providers.gradleProperty("requireNative").orNull?.toBoolean() == true) {
        throw GradleException(message)
    }
    logger.warn("WmLoader: $message")
    return null
}

fun prepareRuntime(): Triple<Launch, File, File> {
    val version = providers.gradleProperty("version").orNull ?: "26.3"
    val launch = launchFor(version)
    val run = runDir()
    val mods = file(providers.gradleProperty("mods").orNull ?: File(run, "mods").path)
    File(run, "profiles").mkdirs()
    File(run, "logs").mkdirs()
    mods.mkdirs()
    // профиль версии всегда кладём рядом, чтобы агент нашёл его без правок конфига
    val profileSource = file("profiles/minecraft-26.3.json")
    if (profileSource.isFile) {
        profileSource.copyTo(File(run, "profiles/minecraft-26.3.json"), overwrite = true)
    }
    val config = File(run, "wmloader.json")
    if (!config.isFile) {
        config.writeText(
            """
            {
              "profile": "minecraft-26.3",
              "profilesDir": "profiles",
              "modsDir": "mods",
              "nativeLib": "libwmloader.dylib",
              "mode": "agent",
              "side": "auto",
              "strict": false,
              "verify": false,
              "contentProviders": [],
              "events": [],
              "publishSnapshot": false
            }
            """.trimIndent() + "\n"
        )
    }
    return Triple(launch, run, mods)
}

tasks.register<JavaExec>("runClient") {
    group = "application"
    description = "Настоящий клиент 26.3 с агентом (нужно разрешение владельца машины: открывается окно)"
    dependsOn(agentJar)
    val launch = providers.provider { prepareRuntime() }
    mainClass = "net.minecraft.client.main.Main"
    doFirst {
        val (prepared, run, _) = launch.get()
        classpath = files(prepared.classpath)
        workingDir = run
        requireNativeOrWarn()?.let { linkConfigNative(run, it) }
        jvmArgs(
            "-XstartOnFirstThread",
            "--sun-misc-unsafe-memory-access=allow",
            "--enable-native-access=ALL-UNNAMED",
            "-javaagent:${tasks.named<Jar>("agentJar").get().archiveFile.get().asFile.absolutePath}",
            "-Dwmloader.home=${run.absolutePath}",
        )
        args(
            "--username", providers.gradleProperty("username").orNull ?: "DevAgent",
            "--version", providers.gradleProperty("version").orNull ?: "26.3",
            "--gameDir", run.absolutePath,
            "--assetsDir", assetsDir(prepared).absolutePath,
            "--assetIndex", providers.gradleProperty("assetIndex").orNull ?: "34",
            "--accessToken", "0",
            "--uuid", "00000000000000000000000000000001",
            "--versionType", "release",
        )
    }
}

tasks.register<JavaExec>("runServer") {
    group = "application"
    // без stdin сервер получает EOF и сразу выходит — держим его открытым, пока процесс не остановят
    standardInput = System.`in`
    description = "Dedicated-сервер без окна с агентом (логи в run/logs)"
    dependsOn(agentJar)
    val launch = providers.provider { prepareRuntime() }
    mainClass = "net.minecraft.server.Main"
    doFirst {
        val (prepared, run, mods) = launch.get()
        classpath = files(prepared.classpath)
        // мир сервера живёт отдельно от каталога загрузчика: проще удалить и получить чистый старт
        val serverDir = File(run, "server")
        serverDir.mkdirs()
        workingDir = serverDir
        File(serverDir, "eula.txt").writeText("eula=true\n")
        File(serverDir, "world/session.lock").delete()
        val props = File(serverDir, "server.properties")
        if (!props.isFile) {
            val port = providers.gradleProperty("serverPort").orNull ?: "25585"
            props.writeText(
                "level-type=minecraft\\:flat\nonline-mode=false\nmax-tick-time=-1\n" +
                    "white-list=false\nsync-chunk-writes=false\nview-distance=6\n" +
                    "server-port=$port\n"
            )
        }
        requireNativeOrWarn()?.let { linkConfigNative(run, it) }
        jvmArgs(
            "--sun-misc-unsafe-memory-access=allow",
            "--enable-native-access=ALL-UNNAMED",
            "-javaagent:${tasks.named<Jar>("agentJar").get().archiveFile.get().asFile.absolutePath}",
            "-Dwmloader.home=${run.absolutePath}",
        )
        args("--nogui", "--universe", serverDir.absolutePath)
        logger.lifecycle("WmLoader: сервер стартует, моды из $mods, мир в $serverDir, логи в ${File(run, "logs")}")
    }
}
