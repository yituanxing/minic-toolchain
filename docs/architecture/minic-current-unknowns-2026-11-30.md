# MiniC 当前不清晰的架构合同与旧实现审计（2026-11-30）

基线：`762a757715018fef1f75fc55479047384549367c`，[核心清理 PR #715](https://github.com/yituanxing/minic-toolchain/pull/715)。本审计单独在 [PR #716](https://github.com/yituanxing/minic-toolchain/pull/716) 完成，不改 #715 的生产 C/H。

**限制：** 已遍历 Git tree 目录清单（全仓 1044 个 blob，`src/` C/H 410 文件），重点逐文件/关键调用链审阅编译器生产入口、clone、Core/ModuleIR、部分大型后端、当前 CI 和 95 个历史 MC 台账。**不是** 410 个文件的逐行全文审读、完整反向调用图、五 ISA ELF/QEMU 认证。

等级：`CURRENT-RED`＝当前分支实际失败；`SOURCE`＝当前代码可证合同/风险但未必有合法 C 错码；`HISTORICAL`＝旧提交有实测但新 HEAD 未复测；`PASS-SCOPED`＝本次特定输入已过，不能推广；`STALE`＝旧文档引用已失效；`NOT-RUN`＝缺新 HEAD 实验。

## P0/P1：核心语义身份与交接合同

| 优先 | 议题 | 生产代码、实证与未清晰处 |
|---|---|---|
| P0 A01 | **真正的强制内联 MC-068 / 函数实例不是代码展开** | `frontend/ast.h` 和 `parser_function.c` 已保存 `is_always_inline`；`compiler/c_lower/core_lower_calls.c:519-715` 只有针对 GNU extern inline 的两种狭窄展开器（简单表达式或局部 ASM），其他 clone 仍可真实 CALL。历史 Linux modpost 报过额外的 `.text → .init.text` 生命周期引用，`__builtin_return_address(0)` caller-frame 合同必须单独证明。旧文档声称属性只 parse-only 已过时。当前特定 frame1 审计样例 PASS，故不能称其仍当前错编。|
| P0 A02 | **预算落空时是否有安全 generic fallback（MC-043）** | 当前 `inline_integer.c` 到 2048 上限采用 `continue`；过去台账（MC-043:493-501）明确反对无条件软退化，记有 `__builtin_constant_p`、frame 和 caller-context GNU 差分。新 2049-callsite fixture 当前 PASS，但本次编译日志没有显示 `MINIC_INLINE_INTEGER_SPECIALIZATION_V0`，**未证明真正触发预算**。须恢复历史 exact hostile 8 例并要求确切 quota-hit 证据，分别测可安全退化与必须诊断。|
| P0 A03 | **x86 head 物理地址与链接 VMA 混用 MC-076** | `target/x86_64/codegen.c:x86_head_plan_address_roles` 仍需跨函数、内存别名、参数返回链的来源证明。历史异址 GNU ELF/native 真实错码已记录，后续仅能针对可证路径修正或拒编。新 HEAD 未重跑真实 Linux pre-MMU；绝不能只用单个 global_id 当 use role。|
| P1 A04 | **GNU error/warning 函数属性（MC-085）没有独立语义诊断所有者** | `frontend/ast.h:423-426` 保存 message；`compiler/inline_integer.c` 读取 error 仅限制 clone；`Core callee` 的 linker spelling 不等于声明源身份。由于 source_label emission roots 与真实可执行诊断 CFG 不同，不能扫描所有 AST CALL 或所有 Core CALL。一份 compiler-owned CALL declaration/provenance sidecar 与诊断专用可达性查询尚未实现；历史 16 个 GNU O0/O2 差分是 HISTORICAL，不是当前 exact-head PASS。|
| P1 A05 | **Source ASM 接受后 MachineIR 拒绝（MC-007/008）** | 当前 Core 已按 caller 选出组合 clone，但真实 `.balign 8` GNU `i` 输入在 x86 Typed MachineIR `stage=select` 失败。证据：[Actions #46280894860](https://github.com/yituanxing/minic-toolchain/actions/runs/46280894860)；原始审计用例仍在 `tests/compiler/audit/mc00{7,8}_*_gnu_immediate_gap.c`。生产端与机器端共同的 GNU constraint/operand form 合同未封闭。|
| P1 A06 | **Source label → Core block → 静态跳表 relocation MC-072** | 共享 `FunctionBody` 的特化 clone 抑制原始 label 别名，而静态 computed-goto 表可能继续引用 `.Luser_N`。旧四目标 `-S` 有缺失符号定义，当前 HEAD 未重测 ELF/QEMU。必须一次确定每实例 label/reloc 所有权，不能任意附加到某个 clone。|
| P1 A07 | **Live ASM symbol roots：遗漏与误保留 MC-064** | 当前 `compiler/core_reachability.c` 同时处理 typed Core ASM 引用、纯模板 token、Source-derived ASM 保活根。三者分工不同；历史 ELF 曾有 undefined static symbol，后又有死函数过度保活。迁移为以**活 Core ASM 实例**的 typed reloc edges 为主，再有证据地退休冗余的 Source root；裸文本仍须保守。|
| P1 A08 | **Source/Machine 专项 ASM 语义分裂（MC-050/062/037/045）** | x86 现有 `asm_contract_source.c` 约 5685 行、`asm_contract.c`、`machine_core_select.c` 约 11449 行；Loong 另有源/emit。历史 GNU 样例观察过 cv、memory symbol、`+r` 输出初值分裂。**源资格、Core 语义、Target 机器实施不是无用重复**；要统一单一 operand contract，再删证明重复的匹配器。|

## P1/P2：可达性、Core/API、性能

| 优先 | 议题 | 证据等级与限制 |
|---|---|---|
| P1 B01 | **Emission 可达与诊断可达两种目的** | `compiler/core_reachability.c` 保守 root 包括 source labels，遇 indirect branch 可保活全部 blocks；这对输出符号正确，但不能用来决定无效分支里的 `__attribute__((error))` 是否诊断。SOURCE。|
| P2 B02 | **Core BLOCK_ADDRESS 目标活性 MC-073** | `core/core_ir_verify.c` 检验合法 block ID；现有 source label 产生者额外当 root，伪造的合法 Core 生产者可能生成有引用无实体的 block。只算内部 API INVESTIGATING，未证 C wrongcode。|
| P2 B03 | **switch 固定容量** | `compiler/c_lower/core_lower_switch.c` `MINIC_CORE_SWITCH_LABEL_LIMIT=512`；收集函数可返回 UNSUPPORTED。但是本次 513 case + volatile 动态入口 GNU/MiniC 正例 PASS（[Actions #46282384548](https://github.com/yituanxing/minic-toolchain/actions/runs/46282384548)），**不能叫目前已证明的 513-case 错拒**。需跟踪此函数是否实际承接该形式以及如何进入 512 guard。|
| P2 B04 | **Core LP64 preflight 有固定容量** | `target/common/direct_preflight.c:102-109` Core blocks >2048、objects >8192、参数数目 >64 等拒绝。要分别证明 frame/ISA 不可表示与仅临时容器上限，不把合法 C 源大小误当 ABI 上限。SOURCE，尚无定点 GNU 输入差分。|
| P2 B05 | **Clone producer per-source 扫描复杂度** | #715 删除跨所有 FunctionId 查找，但现在同一个热 source 的 clone bucket 依旧顺序比较；最差构造 O(k²) clone-key 检查。暂无时间/RSS/ELF size A/B 性能证据，先测再考虑 key hash，同时保留 section、fact mask 和 first-index 优先级。|
| P2 B06 | **`MinicInlineCallWorklist` OOM fallback** | 当前 `inline_specialize_common.c` 索引内存不足时全 expression arena 扫描是为保证功能不失而设；不是原来每 CALL 扫全部 FunctionId 的旧重复算法。不能直接删，需注入 OOM 与等价性测试。|
| P2 B07 | **常量值 vs 能否省略副作用（MC-047）** | `core_const_eval_integer_with_locals` 与 `minic_core_cfg_pure_call_argument` 证明不同事实。若强行合并会令 statement expression/short circuit 的求值副作用失真。当前仅调查级，未找到当前新 wrongcode。|
| P2 B08 | **跨 MachineIR 指令寄存器生存期** | `target/common/machine_ir_verify.c` 主要做单指令 typed form、物理约束、GNU ASM seal；scratch live-range 需要 ISA selector/frame 合同，尚未见整函数普遍证明。不等于发现寄存器错码，先加负例/运行压测。|

## P1/P2：目标 ABI/内核兼容/历史验收

| 优先 | 议题 | 当前要做的确切验证 |
|---|---|---|
| P1 C01 | RV64 Linux early GOT / pre-MMU（MC-071/075） | 历史 QMP 观察真实 load access fault，随后有 GOT/nonpreemptible 改动。当前 762a7577 缺同次 vmlinux/map/reloc、Image SHA 和 QMP P0/P1，不能把旧错误当最新错误，也不能冒充已启动。|
| P1 C02 | AArch64 vDSO visibility（MC-069） | 历史确有 HIDDEN→DEFAULT/GOT reloc 差分；MC 台账还记录后续 HEAD 在 4108/4108 Linux owner + GNU LD/QEMU 成功。当前属重新认证缺口，不能仅引用早期红项。|
| P1 C03 | Loong B26 越界及机器码大小（MC-070） | 历史 GNU LD/map 有实际错位；新 HEAD 未重做同源 GNU/MiniC 机器代码 size、reloc、最终链接。|
| P2 C04 | RV32/RV64 变参对齐（MC-014/015） | 条目前段仍说 OPEN/ASM-only，但末段已有 GNU GAS/LD/QEMU **各 20/20 PASS**；当前应看作历史定点修复且新 HEAD 未完成全 Linux，不可错误重修。|
| P2 C05 | 目标 ABI acceptance（MC-028/053/057/080） | RV64 int128 shift、soft-float 帮助函数、空 Record、间接变参 Record 历史曾显式错拒；各需当前独立 GNU C 编译和目标 GNU AS/LD/QEMU 确定。|
| P2 C06 | 老的 A64/Loong Aggregate 2KiB 问题（MC-060） | 旧位置 `minic_multi_indirect_record` 的固定 2048 已不在当前 `target/common/lp64_aggregate.c:minic_multi_indirect_record_core`，其注释明确按 sealed Core shape 判断。STALE，不应按旧位点恢复修复；后端帧/copy 仍可能另有限额，要再查。|
| P2 C07 | A64 target default layout（MC-046） | 旧台账指 `aarch64/asm_contract.c` 读取 `minic_default_data_layout`，当前源码已拆源端/机器端，初查该文件无此调用。STALE 候选，需逐调用核对而非机械替换。|

## CI、文档、旧实现的删除准则

- 当前仅 **一个** `.github/workflows/minic-test-content-audit.yml` 工作流，做 C11 `-Werror`、`check-native`、`check-parser`、MiniAS/MiniPP smoke。`Makefile:check-fast` 仅 native + parser；`make bootstrap` 现有 Stage2 脚本却不在该 PR 门禁，Stage4/五 ISA GNU ELF/QEMU/Linux corpus/ASan/paired perf 不在自动 gate。
- #715 精确结果：[Actions #46281518301](https://github.com/yituanxing/minic-toolchain/actions/runs/46281518301) 在 `762a7577` 上 211/211 PASS；这**不覆盖**上述未跑验收。
- 审计 #716 当前额外三个 GNU-O2/MiniC native fixture 通过，特别是 2049 constant-p 试验未产生原 clone 计数标记，**不可误说证实“quota hit 安全”**。见 [审计 CI #46282478743](https://github.com/yituanxing/minic-toolchain/actions/runs/46282478743)。
- `docs/architecture/minic-issue-register.md` 共 95 个 MC 历史项目，旧日志/旧路径大量交错；须分别登记 `first_red_sha`、`fixed_sha`、`current_retest_sha`、`remaining_owner`。MC-029 旧 `src/core/core_lower_if.c` 快照重复描述已失真，现 `src/compiler/c_lower/core_lower_if.c` 使用 `minic_core_local_facts_snapshot`。
- #715 的 `minic_inline_variant_index_build` 仍服务**独立 Core API**，不是 normal Compiler 的第二套全表生产者；`InlineCallWorklist` 的安全 fallback、按 ISA 分离的 ABI 和 SOURCE_ASM/MachineIR 两阶段不应因同名相似就删除。删除旧代码前必须从真实入口证明生产/测试/函数指针/form-ID 消费者为零，并保留错误传播和目标差异。

## 建议实施顺序（不是继续无限扫描）

1. **先关真正确性 P0**：恢复 MC-043/068 完整历史 hostile GNU 差分（包含真正 quota hit）、修 mandatory-inline Caller/CFG 与段生命周期，复验 MC-076 x86 head 身份。
2. **再清跨阶段身份 P1**：MC-085 声明级 CALL provenance、独立 semantic diagnostic CFG；MC-072 标签/重定位及 MC-064 真实 live ASM typed edges，迁移后退休多余 source roots。
3. **批量核对 ASM family P1**：Source 准入和 target machine operands 共用唯一语义合同，按 x86/Loong 家族做原始 GNU/ELF 差分，避免每次补一个模板。
4. **恢复当前分支全验收**：Stage2/Stage4、完整 Linux GNU AS/LD、五目标 QEMU、ASan、编译时间/峰值 RSS/产物 .text size/GNU runtime 对照。未跑不写 PASS。
5. **最后做纯清理**：上面唯一 owner 迁移与运行行为确认后清理旧转发、过时头、死路径和历史门禁，不以单次净删行数替代正确性。

**结论：** 当前的函数实例身份已经收敛，但语言语义的真正 owner、diagnostic CFG 与 emission CFG、source-machine ASM 准入、可达标签/ELF 和跨目标验收仍是主矛盾。以上条目为本轮可溯源的当前清单，不等同于“整个 410 文件所有分支全部读完且所有问题穷尽”。
