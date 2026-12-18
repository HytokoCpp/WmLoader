// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Set;
import net.wmloader.meta.WmMeta;

/**
 * Payload события для мода: байтовая копия типа значения события из {@code .wmMeta}.
 *
 * Поля заполняются <b>по имени</b>: ядро копирует payload в экземпляр типа, который создаёт
 * мод, поэтому смещения берутся из меты, а значения — из аргументов точки профиля. Поле,
 * имени которого Java не знает (или значения которого в этой точке нет), остаётся нулём:
 * мод видит свой тип целиком, а не «половину».
 *
 * Имена, которые Java заполняет (всё остальное — нули):
 * <pre>
 *   x, y, z, bx, by, bz, blockX, blockY, blockZ   позиция блока (i32/i64)
 *   px, py, pz, posX, posY, posZ                  точная позиция игрока или сущности (f64)
 *   itemId, item, itemType                        номер предмета в реестре ITEM (i32/i64)
 *   count, amount, stackCount                     размер стака
 *   hand                                          рука: 0 — основная, 1 — вторая
 *   blockId, block, state                         номер блока в реестре BLOCK
 *   entityId, target, targetId                    номер цели события
 *   playerId, player                              номер игрока
 *   face, direction, side                         грань блока (ordinal Direction)
 *   tick                                          тик кадра мира на момент события
 *   kind                                          номер события (как eventId в wmloader.json)
 * </pre>
 */
public final class EventPayload {

    private static final Set<String> INT_NAMES = Set.of(
            "x", "y", "z", "bx", "by", "bz", "blockX", "blockY", "blockZ",
            "itemId", "item", "itemType", "count", "amount", "stackCount", "hand",
            "blockId", "block", "state", "entityId", "target", "targetId",
            "playerId", "player", "face", "direction", "side", "tick", "kind");

    private static final Set<String> FLOAT_NAMES = Set.of(
            "px", "py", "pz", "posX", "posY", "posZ");

    private static final long ABSENT = Long.MIN_VALUE;

    private final int eventId;
    private final String point;
    private final String typeFqn;
    private final int size;
    private final byte[] buffer;
    private final ByteBuffer view;
    private final WmMeta.Field[] fields;
    private final String[] filledNames;

    private EventPayload(int eventId, String point, WmMeta.Type type) {
        this.eventId = eventId;
        this.point = point;
        this.typeFqn = type.fqn();
        this.size = (int) type.size();
        this.buffer = new byte[size];
        this.view = ByteBuffer.wrap(buffer).order(ByteOrder.LITTLE_ENDIAN);
        this.fields = type.fields().toArray(new WmMeta.Field[0]);
        java.util.List<String> known = new java.util.ArrayList<>();
        for (WmMeta.Field field : fields) {
            if (INT_NAMES.contains(field.name()) || FLOAT_NAMES.contains(field.name())) {
                known.add(field.name());
            }
        }
        this.filledNames = known.toArray(new String[0]);
    }

    /**
     * План публикации: {@code null}, если тип не найден, пуст или больше записи кольца
     * (тогда событие не публикуется, а причина уже в журнале вызывающего).
     */
    public static EventPayload plan(int eventId, String point, WmMeta.Type type, int maxRecord) {
        if (type == null || type.size() <= 0) {
            return null;
        }
        if (type.size() + 8 > maxRecord) {
            return null;
        }
        return new EventPayload(eventId, point, type);
    }

    public int eventId() {
        return eventId;
    }

    public String point() {
        return point;
    }

    public String typeFqn() {
        return typeFqn;
    }

    public int size() {
        return size;
    }

    public String[] filledNames() {
        return filledNames.clone();
    }

    /** Байты payload; один и тот же массив переиспользуется между событиями. */
    public byte[] build(Object self, Object[] args, long tick) {
        java.util.Arrays.fill(buffer, (byte) 0);
        Context context = new Context(self, args, tick, eventId);
        for (WmMeta.Field field : fields) {
            String name = field.name();
            if (FLOAT_NAMES.contains(name)) {
                double value = context.floating(name);
                writeFloating(field, value);
            } else if (INT_NAMES.contains(name)) {
                long value = context.integer(name);
                if (value != ABSENT) {
                    writeInteger(field, value);
                }
            }
        }
        return buffer;
    }

    private void writeInteger(WmMeta.Field field, long value) {
        int offset = (int) field.offset();
        switch (width(field.type(), field.size())) {
            case 1 -> view.put(offset, (byte) value);
            case 2 -> view.putShort(offset, (short) value);
            case 8 -> view.putLong(offset, value);
            default -> view.putInt(offset, (int) value);
        }
    }

    private void writeFloating(WmMeta.Field field, double value) {
        int offset = (int) field.offset();
        String base = base(field.type());
        if (base.equals("f32") || base.equals("float")) {
            view.putFloat(offset, (float) value);
        } else {
            view.putDouble(offset, value);
        }
    }

    private static int width(String type, long declaredSize) {
        String base = base(type);
        return switch (base) {
            case "i8", "u8", "bool" -> 1;
            case "i16", "u16" -> 2;
            case "i64", "u64", "isize", "usize", "f64", "double" -> 8;
            case "i32", "u32", "f32", "float", "char", "enum" -> 4;
            default -> (int) Math.min(Math.max(declaredSize, 1), 8);
        };
    }

    private static String base(String type) {
        int end = 0;
        while (end < type.length()) {
            char symbol = type.charAt(end);
            if (!Character.isLetterOrDigit(symbol)) {
                break;
            }
            end++;
        }
        return type.substring(0, end);
    }

    /** Значения из аргументов точки: разложены по именам один раз на событие. */
    private static final class Context {

        private final Object position;
        private final Object hit;
        private final Object stack;
        private final Object entity;
        private final Object player;
        private final Object hand;
        private final Object state;
        private final long tick;
        private final int eventId;

        Context(Object self, Object[] args, long tick, int eventId) {
            this.tick = tick;
            this.eventId = eventId;
            this.stack = first(self, args, "net/minecraft/world/item/ItemStack");
            Object useOn = first(self, args, "net/minecraft/world/item/context/UseOnContext");
            this.hit = first(self, args, "net/minecraft/world/phys/BlockHitResult");
            this.player = first(self, args, "net/minecraft/world/entity/player/Player");
            this.entity = firstEntity(args);
            this.hand = first(self, args, "net/minecraft/world/InteractionHand");
            this.state = first(self, args, "net/minecraft/world/level/block/state/BlockBehaviour$BlockStateBase");
            Object blockPos = first(self, args, "net/minecraft/core/BlockPos");
            if (blockPos == null && hit != null) {
                blockPos = Mirror.call(hit, "getBlockPos");
            }
            if (blockPos == null && useOn != null) {
                blockPos = Mirror.call(useOn, "getClickedPos");
            }
            if (blockPos == null && player != null) {
                blockPos = Mirror.call(player, "getBlockPosition");
            }
            this.position = blockPos;
        }

        long integer(String name) {
            return switch (name) {
                case "x", "bx", "blockX" -> coordinate("getX");
                case "y", "by", "blockY" -> coordinate("getY");
                case "z", "bz", "blockZ" -> coordinate("getZ");
                case "itemId", "item", "itemType" -> registryId(stack, "ITEM");
                case "count", "amount", "stackCount" -> stack == null ? ABSENT : Mirror.asLong(Mirror.call(stack, "getCount"));
                case "hand" -> handValue();
                case "blockId", "block", "state" -> registryId(state == null ? null : Mirror.call(state, "getBlock"), "BLOCK");
                case "entityId", "target", "targetId" -> entity == null ? ABSENT : Mirror.asLong(Mirror.call(entity, "getId"));
                case "playerId", "player" -> player == null ? ABSENT : Mirror.asLong(Mirror.call(player, "getId"));
                case "face", "direction", "side" -> face();
                case "tick" -> tick;
                case "kind" -> eventId;
                default -> ABSENT;
            };
        }

        double floating(String name) {
            Object source = player != null ? player : entity;
            return switch (name) {
                case "px", "posX" -> Mirror.asDouble(Mirror.call(source, "getX"));
                case "py", "posY" -> Mirror.asDouble(Mirror.call(source, "getY"));
                case "pz", "posZ" -> Mirror.asDouble(Mirror.call(source, "getZ"));
                default -> 0.0;
            };
        }

        private long coordinate(String method) {
            return position == null ? ABSENT : Mirror.asLong(Mirror.call(position, method));
        }

        private long handValue() {
            if (hand != null && hand instanceof Enum<?> value) {
                return value.ordinal();
            }
            return ABSENT;
        }

        private long face() {
            if (hit == null) {
                return ABSENT;
            }
            Object direction = Mirror.call(hit, "getDirection");
            return direction instanceof Enum<?> value ? value.ordinal() : ABSENT;
        }

        private static long registryId(Object value, String registryField) {
            if (value == null) {
                return ABSENT;
            }
            Object id = Mirror.staticCall("net.minecraft.core.registries.BuiltInRegistries",
                    registryField, "getId", Object.class, value);
            return id == null ? ABSENT : Mirror.asLong(id);
        }

        private static Object first(Object self, Object[] args, String internalName) {
            if (matches(self, internalName)) {
                return self;
            }
            if (args != null) {
                for (Object arg : args) {
                    if (matches(arg, internalName)) {
                        return arg;
                    }
                }
            }
            return null;
        }

        /** Цель — первая сущность среди аргументов: получатель точки обычно сам игрок. */
        private static Object firstEntity(Object[] args) {
            if (args != null) {
                for (Object arg : args) {
                    if (arg != null && Mirror.isA(arg, "net/minecraft/world/entity/Entity")
                            && !Mirror.isA(arg, "net/minecraft/world/entity/player/Player")) {
                        return arg;
                    }
                }
                for (Object arg : args) {
                    if (arg != null && Mirror.isA(arg, "net/minecraft/world/entity/Entity")) {
                        return arg;
                    }
                }
            }
            return null;
        }

        private static boolean matches(Object value, String internalName) {
            return value != null && Mirror.isA(value, internalName.replace('/', '.'));
        }
    }
}
