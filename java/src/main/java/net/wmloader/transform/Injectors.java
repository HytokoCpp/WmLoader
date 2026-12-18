// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.transform;

import net.wmloader.profile.InjectKind;
import net.wmloader.profile.RedirectSpec;
import net.wmloader.profile.ResolvedPoint;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.commons.AdviceAdapter;
import org.objectweb.asm.commons.GeneratorAdapter;
import org.objectweb.asm.commons.Method;

/**
 * Реализация типов инъекции. Все они держат стек сбалансированным и не ломают кадры:
 * при {@code EXPAND_FRAMES} {@link AdviceAdapter} сам переписывает StackMapTable, когда
 * появляется новая локальная переменная (нужна только для wrap-return).
 */
public final class Injectors {

    private static final String HOOKS = "net/wmloader/runtime/Hooks";
    private static final Method ENTER_HOOK = Method.getMethod("void enter (int)");
    private static final Method EXIT_HOOK = Method.getMethod("void exit (int)");
    private static final Method WRAP_HOOK = Method.getMethod("java.lang.Object wrap (int, java.lang.Object)");
    private static final Method ENTER_THIS_HOOK = Method.getMethod("void enterThis (int, java.lang.Object)");
    private static final Method ENTER_ARGS_HOOK =
            Method.getMethod("void enterArgs (int, java.lang.Object, java.lang.Object[])");
    private static final Method EXIT_THIS_HOOK = Method.getMethod("void exitThis (int, java.lang.Object)");

    private Injectors() {
    }

    static MethodVisitor apply(MethodVisitor delegate, int access, ResolvedPoint point) {
        String name = point.methodName();
        String desc = point.actualDesc();
        int index = point.index();
        boolean captureThis = "this".equals(point.spec().capture()) && (access & Opcodes.ACC_STATIC) == 0;
        boolean captureArgs = "args".equals(point.spec().capture());
        boolean isStatic = (access & Opcodes.ACC_STATIC) != 0;
        return switch (point.actualKind()) {
            case ADVICE_ENTER -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodEnter() {
                    if (captureArgs) {
                        push(index);
                        if (isStatic) {
                            visitInsn(Opcodes.ACONST_NULL);
                        } else {
                            loadThis();
                        }
                        loadArgsAsObjects(this, desc, isStatic);
                        invokeStatic(Type.getObjectType(HOOKS), ENTER_ARGS_HOOK);
                        return;
                    }
                    if (captureThis) {
                        loadThis();
                        push(index);
                        swap();
                        invokeStatic(Type.getObjectType(HOOKS), ENTER_THIS_HOOK);
                        return;
                    }
                    push(index);
                    invokeStatic(Type.getObjectType(HOOKS), ENTER_HOOK);
                }
            };
            case ADVICE_EXIT -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodExit(int opcode) {
                    if (captureThis) {
                        loadThis();
                        push(index);
                        swap();
                        invokeStatic(Type.getObjectType(HOOKS), EXIT_THIS_HOOK);
                        return;
                    }
                    push(index);
                    invokeStatic(Type.getObjectType(HOOKS), EXIT_HOOK);
                }
            };
            case WRAP_RETURN -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodExit(int opcode) {
                    if (opcode == Opcodes.RETURN || opcode == Opcodes.ATHROW) {
                        push(index);
                        invokeStatic(Type.getObjectType(HOOKS), EXIT_HOOK);
                        return;
                    }
                    Type returnType = Type.getReturnType(desc);
                    if (returnType.getSize() != 1) {
                        // long/double нельзя переставить через swap, а новая локальная ломает
                        // слияние кадров в методах с ветвлениями (проверено JVM: VerifyError).
                        throw new IllegalStateException("wrap-return не поддерживает возврат "
                                + returnType.getClassName() + " в " + name + desc);
                    }
                    // [value] -> [index, value] -> [index, Object] -> [Object] -> [value']
                    push(index);
                    swap();
                    box(returnType);
                    invokeStatic(Type.getObjectType(HOOKS), WRAP_HOOK);
                    unbox(returnType);
                }
            };
            case REDIRECT_CALL -> redirect(delegate, point.redirect());
            case FIELD_GET -> fieldAccess(delegate, point, false);
            case FIELD_PUT -> fieldAccess(delegate, point, true);
            default -> throw new UnsupportedOperationException(
                    "тип инъекции " + point.actualKind().jsonName() + " не реализован в этой сборке");
        };
    }

    /** Подмена вызова: совпавший {@code owner.name desc} заменяется на явно заданный статический хендлер. */
    private static MethodVisitor redirect(MethodVisitor delegate, RedirectSpec spec) {
        String owner = spec.owner().replace('.', '/');
        String handlerOwner = spec.handlerOwner().replace('.', '/');
        return new MethodVisitor(Opcodes.ASM9, delegate) {
            @Override
            public void visitMethodInsn(int opcode, String currentOwner, String name, String descriptor, boolean isInterface) {
                if (currentOwner.equals(owner) && name.equals(spec.name()) && descriptor.equals(spec.desc())) {
                    super.visitMethodInsn(
                            Opcodes.INVOKESTATIC, handlerOwner, spec.handlerName(), spec.handlerDesc(), false);
                } else {
                    super.visitMethodInsn(opcode, currentOwner, name, descriptor, isInterface);
                }
            }
        };
    }

    /** Упаковка значения поля по дескриптору: хук принимает Object, примитивы боксятся вручную. */
    private static void boxField(MethodVisitor visitor, String desc) {
        String wrapper = switch (desc) {
            case "I" -> "java/lang/Integer";
            case "Z" -> "java/lang/Boolean";
            case "B" -> "java/lang/Byte";
            case "S" -> "java/lang/Short";
            case "C" -> "java/lang/Character";
            case "J" -> "java/lang/Long";
            case "F" -> "java/lang/Float";
            case "D" -> "java/lang/Double";
            default -> null;
        };
        if (wrapper == null) {
            return;
        }
        visitor.visitMethodInsn(Opcodes.INVOKESTATIC, wrapper, "valueOf",
                "(" + desc + ")L" + wrapper + ";", false);
    }

    /** push индекса точки без создания адаптера: ICONST/BIPUSH/SIPUSH/LDC. */
    private static void pushInt(MethodVisitor visitor, int value) {
        if (value >= -1 && value <= 5) {
            visitor.visitInsn(Opcodes.ICONST_0 + value);
        } else if (value >= Byte.MIN_VALUE && value <= Byte.MAX_VALUE) {
            visitor.visitIntInsn(Opcodes.BIPUSH, value);
        } else if (value >= Short.MIN_VALUE && value <= Short.MAX_VALUE) {
            visitor.visitIntInsn(Opcodes.SIPUSH, value);
        } else {
            visitor.visitLdcInsn(value);
        }
    }

    /**
     * Аргументы метода массивом {@code Object[]} — чисто на стеке, без новых локальных
     * переменных: так кадры (StackMapTable) остаются валидными без пересчёта, а примитивы
     * упаковываются по своему дескриптору.
     */
    private static void loadArgsAsObjects(GeneratorAdapter adapter, String desc, boolean isStatic) {
        Type[] arguments = Type.getArgumentTypes(desc);
        adapter.push(arguments.length);
        adapter.newArray(Type.getType(Object.class));
        int slot = isStatic ? 0 : 1;
        for (int index = 0; index < arguments.length; index++) {
            Type argument = arguments[index];
            adapter.dup();
            adapter.push(index);
            // visitVarInsn, а не loadLocal: AdviceAdapter ещё не знает типов локальных
            // переменных на входе метода (loadLocal требует зарегистрированный тип)
            adapter.visitVarInsn(argument.getOpcode(Opcodes.ILOAD), slot);
            if (argument.getSort() == Type.OBJECT || argument.getSort() == Type.ARRAY) {
                // ссылка уже Object-совместима
            } else {
                adapter.box(argument);
            }
            adapter.arrayStore(Type.getType(Object.class));
            slot += argument.getSize();
        }
    }

    /**
     * Доступ к полю. Стек до инструкции: {@code [owner]} для get и {@code [owner, value]} для put;
     * оба значения категории 1 (для категории 2 — явный отказ при трансформации).
     * После хука исходная инструкция выполняется как обычно (наблюдение, не подмена).
     */
    private static MethodVisitor fieldAccess(MethodVisitor delegate, ResolvedPoint point, boolean put) {
        String owner = point.candidate().className().replace('.', '/');
        String name = point.methodName();
        String desc = point.actualDesc();
        int index = point.index();
        return new MethodVisitor(Opcodes.ASM9, delegate) {
            @Override
            public void visitFieldInsn(int opcode, String currentOwner, String fieldName, String fieldDesc) {
                boolean match = opcode == (put ? Opcodes.PUTFIELD : Opcodes.GETFIELD)
                        && currentOwner.equals(owner)
                        && fieldName.equals(name)
                        && fieldDesc.equals(desc);
                if (!match) {
                    super.visitFieldInsn(opcode, currentOwner, fieldName, fieldDesc);
                    return;
                }
                if (Type.getType(fieldDesc).getSize() != 1) {
                    throw new IllegalStateException("field-" + (put ? "put" : "get")
                            + " не поддерживает поле категории 2: " + fieldName + " " + fieldDesc);
                }
                if (put) {
                    // [o, v] -> dup2 -> [o, v, o, v] -> push idx -> dup_x2 -> pop -> (idx, o, v)
                    // хук снимает (idx, o, v), исходная пара [o, v] остаётся для PUTFIELD
                    visitInsn(Opcodes.DUP2);
                    pushInt(this, index);
                    visitInsn(Opcodes.DUP_X2);
                    visitInsn(Opcodes.POP);
                    boxField(this, desc);
                    visitMethodInsn(Opcodes.INVOKESTATIC, HOOKS, "fieldSet",
                            "(ILjava/lang/Object;Ljava/lang/Object;)V", false);
                } else {
                    // [o] -> dup -> [o, o] -> push idx -> swap -> (idx, o) -> хук -> снять результат
                    // оставляем ровно один [o], чтобы GETFIELD сработал как раньше
                    visitInsn(Opcodes.DUP);
                    pushInt(this, index);
                    visitInsn(Opcodes.SWAP);
                    visitMethodInsn(Opcodes.INVOKESTATIC, HOOKS, "fieldGet",
                            "(ILjava/lang/Object;)Ljava/lang/Object;", false);
                    visitInsn(Opcodes.POP);
                }
                super.visitFieldInsn(opcode, currentOwner, fieldName, fieldDesc);
            }
        };
    }

    static boolean needsMethodBody(InjectKind kind) {
        return kind != null;
    }
}
