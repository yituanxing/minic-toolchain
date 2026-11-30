# MiniC 复杂架构重构主线：根因聚类与依赖图（2026-11-30）

基线：`762a757715018fef1f75fc55479047384549367c`（#715 已通过 C11 -Werror + 211/211 native），调研分支 #716；只记录需跨模块重构的问题。局部 512-case 限额、单条 ASM 模板、单个目标指令缺口、函数重复扫描均不作为本页首要工作。这里是基于源码生产路径的静态合同审查，**不是所有分支的动态正确性证明或全部 410 个源文件逐行阅读**。

## 五个复杂根因，明确哪些属于同一项目

### R1：调用实例上下文 + 通用函数内联（第一优先级，最大改动）

- **源码定位**：`src/frontend/ast.h:MinicFunction` / `parser_function.c`；`src/compiler/inline_integer.c`、`inline_symbolic.c`、`inline_boolean.c`、`inline_specialize_common.c`；`src/compiler/c_lower/core_lower_calls.c:core_select_direct_call_specialization,core_lower_straight_gnu_inline,core_lower_qualified_local_asm_inline`；`src/compiler/core_function_set.c`。
- **已经统一的部分**：三个特化 pass 产生的 source→clone 有一个 append-only owner；进入 Core 冻结为只读 CSR；共享 `FunctionBody` 的 AST CALL 不原地改写；Core 根据每个 caller 的事实单独选择。
- **真正未统一**：clone 是“分化后的独立函数”，不是“把函数体物理展开到 caller”。当前只有少数 `gnu extern inline always_inline` 的简单表达式 / 局部 ASM 形状能 source-shape 展开；一般 caller-local CFG、return/多出口、局部对象、cleanup、label/asm goto、varargs、frame/address context 等没有完整通用算法。源属性已保存（不能再说被全部 parse-only 丢弃），但全合同没有在 Core 中落实。
- **同一根因导致**：MC-043 clone quota/`__builtin_constant_p` 语义；MC-068 `always_inline` 的 caller frame/`.init.text` 生命周期；部分 MC-007/008 调用事实组合；caller-specific 诊断以及 computed-goto owner 的上游限制。
- **实施**：先定义不可变 `CallInstanceContext {source_decl_id, canonical_body_id, caller_instance_id, callsite_id, proven_arguments, inline_requirement, section/lifetime, source_location}`。它不是实际已存在的类型，属于新合同方案。然后在 Core 级实现真正 CFG/instruction inline expansion：参数评价一次、局部对象重映射、return→join（若无 PHI 使用现有对象/CFG 合流）、多出口 cleanup、label/asm owner 重映射。无法证明合法必须内联的输入必须精准 fail-closed；普通 optional clone 保留不改变语义的 fallback。
- **退役条件**：通用 inliner 覆盖旧两条 source-shape 展开、Caller context/ABI/section/asm 语义通过后，才删除它们；若某条机器 builtin 仍需要特殊源效果，保留作为独立且有测试的 Target builtin 合同。不能先删两个入口“证明没有重复”。
- **验收**：源级 GNU O0/O2 反例；`__builtin_return_address`/`constant_p`；多调用者不同常量；GNU inline/extern inline 两套链接语义；.text→.init.text ELF relocation/modpost；多 CFG/asm goto/cleanup；五目标运行、编译时间和内存 A/B。新审计 frame1 和 2049 constant-p 特定输入已 PASS，但没有证明所有 quota path。

### R2：声明 / callsite / Core / 机器 ELF 四种身份与三类可达性（第二优先级）

- **源码定位**：`frontend/ast.h` FunctionId + assembler_name + `error_message/warning_message`，`compiler/inline_specialize_common.h` selected ExpressionId + variant index，`compiler/module_ir_build.c:module_capture_function`、`compiler/core_reachability.c:scan_core_function,scan_core_inline_asm,minic_core_function_set_close_reachability`、`compiler/core_function_set.c:minic_complete_core_function_set_reachability`，`core/core_ir.h`。
- **根因**：source declaration ID、canonical Body owner、clone/call instance ID、linker symbol spelling、Codegen block/ASM label **不是同一实体**。例如 Core CALL 只按 assembler spelling 闭包跟踪，可能有同名不同声明；Source 的 `error/warning` 属性在进入纯机器 ModuleIR 后不应该丢掉，却也不能按机器符号名回查，因为不同声明可同名。`core_reachability.c` 为 ELF emission 保留 source labels、computed goto 全 block、ASM 纯文本 token，这是保守输出闭包，不等同于可执行诊断 CFG。
- **实施**：借 R1 的 immutable CallInstanceContext，发布 **compiler-only declaration/callsite provenance sidecar**；建立明确的三种查询：① source semantic execution / compiletime diagnostics reachability；② typed Core reference graph / link-time relocation reachability；③ conservative machine emission roots，针对无 typed reference 的原始 ASM 保底。每条图边有 declaration、function/block/object/label owner 和 evidence kind；同一个 Runtime ELF 符号可以由多个 source ID 引用，但语义错误/警告必须定位 source ID。
- **同一项目承接**：MC-085 diagnostics；MC-064 ASM-only static 函数漏保活/过保活；MC-072 clone + static computed-goto 表 label owner；MC-073 `BLOCK_ADDRESS` Core API 极端情况。不要把四项分成四次各加一套扫描的补丁。
- **退役条件**：typed live-ASM edges 与 relocation graph 证实取代对应旧 Source hints 后再删除它们；**裸 ASM 全文本只有名字没有 C 身份，仍需保守边界**。冻结 AST 销毁前完成全部 compiler-only provenance 消费，Target 后端不得重新借 C Program。
- **验收**：dead goto 不触发 error，live 触发；warning 非 fatal；两个 C declarations 同一 assembler symbol 不误报；clone 多 caller 跳转 label relocation；GNU GAS/LD/QEMU；dead static ASM-only 不误保活，live static 不丢。

### R3：Source GNU ASM → Core effects → Typed MachineIR 的一份语义许可合同（第三优先级）

- **源码定位**：`src/target/x86_64/asm_contract_source.c` (5685 lines)、`asm_contract.c`、`machine_core_select.c` (11449 lines)、`machine_gnu_asm.c`；`src/compiler/c_lower/core_lower_asm*.c`；`src/target/common/machine_core_coverage.c:machine_source_asm_matches_core,machine_selected_asm_matches_core`；`src/target/common/machine_ir_verify.c`。AArch64/Loong/RISC-V 具有目标自有 form。
- **根因**：Source 根据 GNU template/constraint 判定合法，Core 封装操作数/副作用，Machine 重新审查某些类型、cv、立即量/符号身份和输出行为；当前存在 Source 接受而 machine select 拒绝或 machine 改写读写语义的历史反例。不能靠机械合并 Source + Machine 文件：其中一层管 GNU C 可接受性，一层管合法物理机器编码和 ABI，这是不同责任。
- **实施**：为各目标的有限 `MachineAsmForm` 设计一个不可变 typed `AsmOperandContract`（角色、size、cv、in/out/+r、immediate vs reloc、symbol addend、clobber、volatile/memory、可用 ISA profile、source span）。Source 只验证 source→form 的 eligibility；Core 产生该 form 的有类型执行效果；Machine 严格证明物理操作数满足同一个 contract，并验证 source occurrence seal。**共享规则生成/规范化**，ISA 编码保持目标独立。
- **同一项目承接**：MC-007/008 `.balign 8` 真实 GNU ASM、MC-050/062 x86 output cv/memory reloc、MC-037/045 Loong 输出 `+r` 旧值以及 MCU 特定家族；不要一次写巨大通用 assembler parser。
- **退役条件**：每组旧 matcher 的所有正/负模板和 GNU ELF relocation oracle 映射到新 form，删除重复 semantic gate；Target 物理选择和 source raw template emission 如有真实用途保留。
- **验收**：各 GNU ASM form 的同源 GCC/MiniC + GNU AS/ELF/readelf + native/QEMU；错误约束准确拒绝且不产生部分 .s；检查字节/寄存器/clobber/relocation/memory effect；性能基准避免一次重复解析模板。

### R4：Frontend 动态 AST arena 的可变借用 + 递归解析事务安全（第四优先级，广泛但可独立）

- **源码定位**：`src/frontend/ast_storage.h:minic_ast_grow_array` 实际 `realloc`；`src/frontend/ast.c:minic_c0_program_add_expression,add_function,add_record`；`parser_static_initializer.c`、`parser_runtime_initializer.c`、`parser_record.c`、`parser_builtins.c`。
- **根因**：`ExpressionId/RecordId/FunctionId` 是稳定语义句柄，`MinicExpression*/MinicRecord*/MinicFunction*` 是会因 arena grow 失效的借用指针。许多 Parser 函数可能在递归 parse、匿名 record、sizeof、builtin 等中新增 arena 元素，旧 UAF 在 MC-002/003/023/035/039/049/056/061/077 等出现过。旧项不少已修，**不意味着当前代码同类路径还存在实际 UAF**，但 contract 仍依赖每位开发者记住手工 snapshot/reacquire。
- **实施**：不建议一次改用全量 GC/永久指针 arena。先为写入操作标注 may-grow arenas，明确稳定 ID、值快照与只读短期借用三种 API；递归 parse/目标 builtin 返回后强制用 ID 重新取记录。将表达式 overflow-owned 数据的 append/discard/rollback 所有权规定为原子事务；用 ASan + 强制容量边界探针检验，不用“几次普通输入没崩”做安全证明。
- **退役条件**：原来各处“特殊值快照”只在有统一替代所有权证明后删除，避免为了减少行数重新出现 UAF。
- **验收**：全目标 ASan/UBSan、arena 增长相位 15/16/17、127/128/129，parser rollback、deep recursive designated initializer、匿名 tag/record、builtin、OOM 注入。

### R5：地址/ABI 来源证明与五目标机器输出合法性（可与其他三线并行，不能强行合并 ISA）

- **源码定位**：`src/target/x86_64/codegen.c:x86_head_plan_address_roles` + `machine_core_select.c`；`src/target/common/direct_preflight.c`/`machine_ir_verify.c`/`machine_core_coverage.c`；`src/target/riscv64`、`aarch64`、`loongarch64` 各自 relocation/ABI 阶段。
- **根因**：一个 Core `GLOBAL_ADDRESS` 在 x86 Linux pre-MMU 可能被当物理访存地址，也可能被转换为数值型链接 VMA；其意义不能由 global_id 决定，跨函数/指针对象/alias 传播仍是证明难点。RISC-V PIC/GOT、A64 vDSO visibility、Loong B26/代码体积则是各自 ISA/ABI 合同，并非一个全局“后端 bug”。
- **实施**：在 Target 前端/共用 Core fact 证明提供**use-role provenance**（physical dereference/link VMA/unknown + escape and alias），机器仅按经过验证的角色选 relocation；unknown 的内核敏感模式 fail-closed。保留各 ISA 独立的重定位种类、寄存器/帧/代码大小策略；统一抽象只限“符号 visibility/preemptibility 和 use-role 需求”。
- **验收**：同一原 GNU .i → MiniC/GCC GNU AS/LD，readelf relocation，x86 copied-head physical offset native，RV64 exact Image+QMP，A64 vDSO ELF/QEMU，Loong B26 GNU LD/QEMU；Stage2/Stage4 与 5-target paired build-time/RSS/.text 大小比较。

## 关键依赖，不要交叉返工

```text
R1 CallInstanceContext ───────┬──> R2 Compiler-only CALL provenance / diagnostics
                               ├──> R2 per-instance label / relocation owner
                               └──> R3 ASM source-use provenance
R2 typed relocation live edges ─┴──> R5 machine symbol/use-role emission
R4 Frontend mutation/borrow safety -> 上面所有 Source 身份迁移的可靠前置
R3 GNU ASM contract ─────────────────> R5 typed MachineIR / target validation
```

优先以 R1/R2 的共享语义合同为主：**不应先分别修 MC-085、MC-064、MC-072，再在通用 inliner 完成后全部重写。** R4 可并行审查，不强求先把 Frontend 完整重构，先守住新增 Sidecar 不借用会扩容的 AST 指针。R3 先设计 form contract，再逐家族替换；R5 与 R1 部分并行。

## 当前保留什么、不算旧实现

- #715 的 per-source clone ledger 与 Core immutable CSR，现有调用事实证明。
- 独立 Core API 需要的 one-shot variant index build（不是生产流程多一份扫描）。
- InlineCallWorklist 的 OOM live scan 安全路径（不同于旧 clone lookup）。
- Source/C semantic contract 与 Machine ISA/physical validation 的**独立**检验；不能仅因同名就删。
- 未有 typed relocation 的原始 GNU ASM 保守 token root、目标可验证的 fallback。
- 五个 Target 不同的 ABI/机器 opcode、PE/ELF relocation 和 preflight 设计。
- 已有的 Parser arena snapshot/reacquire 防 UAF 逻辑。

## 本轮停止条件（审计）

本轮仅**分类、源码交叉复核和建立依赖/迁移方案**，生产 C/H 净改动为 0。没有宣称 Stage4、Linux、5-ISA QEMU 或 A/B 性能已通过。#715 exact-head [Actions #46281518301](https://github.com/yituanxing/minic-toolchain/actions/runs/46281518301) 211/211 native；#716 额外 audit fixture 的 [Actions #46282717569](https://github.com/yituanxing/minic-toolchain/actions/runs/46282717569) 为 214/214 native（但 2049 fixture 无配额命中记录、不能反推 MC-043 全闭）。
