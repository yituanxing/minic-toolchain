/* P43: source CALL IDs must remain canonical even when several AST passes
 * successively choose a clone for the same expression. The transient plan
 * is discarded before Core lowering, which independently resolves the
 * executable callee from the active caller's proven facts. */
#include "compiler/inline_specialize_common.h"

#include <stdio.h>

#define CHECK(test, id) do { if (!(test)) return (id); } while (0)

/* The common unit also provides the source-owner worklist.  This small
 * contract test deliberately does not construct an owner index. */
bool minic_perf_program_build_expression_source_owners(
    const MinicC0Program *program, size_t function_limit,
    MinicFunctionId *owners, size_t owner_count) {
    (void)program;
    (void)function_limit;
    (void)owners;
    (void)owner_count;
    return false;
}

static int test_call_plan(void) {
    MinicFunction functions[7] = {0};
    MinicExpression expressions[6] = {0};
    MinicC0Program program = {0};
    MinicInlineCallPlan plan = {0};

    program.functions = functions;
    program.function_count = 3U;
    program.expressions = expressions;
    program.expression_count = 3U;

    expressions[0].kind = MINIC_EXPRESSION_CALL;
    expressions[0].value.call.function_id = 0U;
    expressions[1].kind = MINIC_EXPRESSION_INTEGER;
    expressions[2].kind = MINIC_EXPRESSION_CALL;
    expressions[2].value.call.function_id = 1U;

    CHECK(minic_inline_call_plan_initialize(&plan, &program), 1);
    CHECK(!minic_inline_call_plan_initialize(&plan, &program), 2);
    CHECK(minic_inline_call_plan_get(&plan, 0U) == 0U, 3);
    CHECK(minic_inline_call_plan_get(&plan, 2U) == 1U, 4);
    CHECK(minic_inline_call_plan_get(&plan, 1U) == MINIC_FUNCTION_INVALID, 5);

    /* Clones appended by successive integer/symbolic/boolean passes. */
    program.function_count = 6U;
    CHECK(minic_inline_call_plan_set(&plan, 2U, 3U), 6);
    CHECK(minic_inline_call_plan_set(&plan, 0U, 4U), 7);
    CHECK(minic_inline_call_plan_set(&plan, 2U, 5U), 8);
    CHECK(minic_inline_call_plan_get(&plan, 0U) == 4U, 9);
    CHECK(minic_inline_call_plan_get(&plan, 2U) == 5U, 10);
    CHECK(expressions[0].value.call.function_id == 0U, 11);
    CHECK(expressions[2].value.call.function_id == 1U, 12);

    /* A later-cloned FunctionBody appends a previously nonexistent CALL.
     * The plan must expand without losing earlier selections or modifying
     * the just-appended canonical expression. */
    expressions[3].kind = MINIC_EXPRESSION_CALL;
    expressions[3].value.call.function_id = 2U;
    expressions[4].kind = MINIC_EXPRESSION_INTEGER;
    expressions[5].kind = MINIC_EXPRESSION_CALL;
    expressions[5].value.call.function_id = 0U;
    program.expression_count = 6U;
    CHECK(minic_inline_call_plan_get(&plan, 3U) == 2U, 13);
    CHECK(minic_inline_call_plan_get(&plan, 5U) == 0U, 14);
    CHECK(minic_inline_call_plan_set(&plan, 5U, 3U), 15);
    CHECK(minic_inline_call_plan_get(&plan, 0U) == 4U, 16);
    CHECK(minic_inline_call_plan_get(&plan, 2U) == 5U, 17);
    CHECK(minic_inline_call_plan_get(&plan, 3U) == 2U, 18);
    CHECK(minic_inline_call_plan_get(&plan, 5U) == 3U, 19);
    CHECK(expressions[5].value.call.function_id == 0U, 20);

    CHECK(!minic_inline_call_plan_set(&plan, 1U, 3U), 21);
    CHECK(!minic_inline_call_plan_set(&plan, 6U, 3U), 22);
    CHECK(!minic_inline_call_plan_set(&plan, 3U, 7U), 23);
    CHECK(minic_inline_call_plan_get(&plan, 6U) == MINIC_FUNCTION_INVALID, 24);
    CHECK(expressions[0].value.call.function_id == 0U &&
          expressions[2].value.call.function_id == 1U &&
          expressions[3].value.call.function_id == 2U &&
          expressions[5].value.call.function_id == 0U, 25);

    minic_inline_call_plan_destroy(&plan);
    CHECK(plan.program == NULL && plan.selected == NULL &&
          plan.selected_count == 0U, 26);
    CHECK(minic_inline_call_plan_get(&plan, 0U) == MINIC_FUNCTION_INVALID, 27);
    CHECK(minic_inline_call_plan_initialize(&plan, &program), 28);
    CHECK(minic_inline_call_plan_get(&plan, 0U) == 0U &&
          minic_inline_call_plan_get(&plan, 2U) == 1U &&
          minic_inline_call_plan_get(&plan, 5U) == 0U, 29);
    minic_inline_call_plan_destroy(&plan);
    return 0;
}

/* The Compiler/Core boundary publishes one immutable candidate list per
 * canonical source, while dynamic calls still prove their own facts. */
static int test_variant_index(void) {
    MinicFunction functions[7] = {0};
    MinicC0Program program = {0};
    MinicInlineVariantIndex index = {0};
    const MinicFunctionId *variants = NULL;
    size_t count = 0U;
    program.functions = functions;
    program.function_count = 7U;
    functions[2].is_integer_specialization = true;
    functions[2].specialization_source = 1U;
    functions[3].is_integer_specialization = true;
    functions[3].specialization_source = 0U;
    functions[4].is_integer_specialization = true;
    functions[4].specialization_source = 1U;
    functions[6].is_integer_specialization = true;
    functions[6].specialization_source = 1U;
    CHECK(minic_inline_variant_index_build(&program, &index), 34);
    CHECK(!minic_inline_variant_index_build(&program, &index), 35);
    CHECK(minic_inline_variant_index_range(&index, &program, 1U, &variants, &count), 36);
    CHECK(count == 3U && variants[0] == 2U &&
          variants[1] == 4U && variants[2] == 6U, 37);
    CHECK(minic_inline_variant_index_range(&index, &program, 0U, &variants, &count), 38);
    CHECK(count == 1U && variants[0] == 3U, 39);
    CHECK(minic_inline_variant_index_range(&index, &program, 5U, &variants, &count), 40);
    CHECK(count == 0U && variants == NULL, 41);
    CHECK(!minic_inline_variant_index_range(&index, &program, 7U, &variants, &count), 42);
    program.function_count = 6U;
    CHECK(!minic_inline_variant_index_range(&index, &program, 1U, &variants, &count), 43);
    program.function_count = 7U;
    minic_inline_variant_index_destroy(&index);
    CHECK(index.program == NULL && index.offsets == NULL &&
          index.variants == NULL && index.function_count == 0U, 44);
    CHECK(!minic_inline_variant_index_range(&index, &program, 1U, &variants, &count), 45);
    functions[6].specialization_source = 7U;
    CHECK(!minic_inline_variant_index_build(&program, &index), 46);
    CHECK(index.program == NULL && index.offsets == NULL, 47);
    minic_inline_variant_index_destroy(&index);
    return 0;
}

/* Three producer passes share one append ledger; the Core catalog is
 * frozen from exactly these IDs, without an independent global source scan. */
static int test_producer_to_core_catalog(void) {
    MinicFunction functions[8] = {0};
    MinicC0Program program = {0};
    MinicInlineCallPlan plan = {0};
    MinicInlineVariantIndex frozen = {0};
    MinicInlineSpecializationKey key;
    const MinicFunctionId *ids = NULL;
    size_t n = 0U;
    program.functions = functions;
    program.function_count = 3U;
    functions[1].parameter_count = 1U;
    CHECK(minic_inline_call_plan_initialize(&plan, &program), 48);
    minic_inline_spec_key_clear(&key);
    key.integer_known[0] = true;
    key.integer_bits[0] = 41U;
    CHECK(minic_inline_spec_find_variant(
        &plan, &functions[1], NULL, 1U, &key,
        MINIC_INLINE_SPEC_FACT_INTEGER, 0U) == MINIC_FUNCTION_INVALID, 49);
    for (MinicFunctionId id = 3U; id <= 5U; ++id) {
        MinicFunction *clone = &functions[id];
        clone->is_integer_specialization = true;
        clone->specialization_source = 1U;
        clone->parameter_count = 1U;
        clone->specialization_integer_known[0] = true;
        clone->specialization_integer_bits[0] = (uint64_t)(40U + id - 3U);
        program.function_count = id + 1U;
        CHECK(minic_inline_call_plan_register_variant(&plan, 1U, id), 50);
        CHECK(!minic_inline_call_plan_register_variant(&plan, 1U, id), 51);
    }
    CHECK(minic_inline_spec_find_variant(
        &plan, &functions[1], NULL, 1U, &key,
        MINIC_INLINE_SPEC_FACT_INTEGER, 0U) == 4U, 52);
    CHECK(minic_inline_spec_find_variant(
        &plan, &functions[1], NULL, 1U, &key,
        MINIC_INLINE_SPEC_FACT_INTEGER, 5U) == MINIC_FUNCTION_INVALID, 53);
    CHECK(minic_inline_variant_index_publish(&plan, &frozen), 54);
    CHECK(!minic_inline_variant_index_publish(&plan, &frozen), 55);
    minic_inline_call_plan_destroy(&plan);
    CHECK(minic_inline_variant_index_range(
        &frozen, &program, 1U, &ids, &n), 56);
    CHECK(n == 3U && ids[0] == 3U && ids[1] == 4U && ids[2] == 5U, 57);
    CHECK(minic_inline_variant_index_range(
        &frozen, &program, 2U, &ids, &n), 58);
    CHECK(n == 0U && ids == NULL, 59);
    minic_inline_variant_index_destroy(&frozen);
    CHECK(frozen.program == NULL && frozen.offsets == NULL, 60);
    return 0;
}

/* An unrelated longer ASM symbol must not retain an inline function.
 * The source symbol probe and the sealed Core output share this rule. */
static int test_opaque_asm_symbol_identity(void) {
    MinicC0Program program = {0};
    MinicFunction function = {0};
    MinicFileAsm file = {0};
    MinicInlineAsm source = {0};
    function.name = "foo";
    function.name_length = 3U;
    file.text = "call foobar\n.long _foo\n";
    file.length = sizeof("call foobar\n.long _foo\n") - 1U;
    source.template_text = "call foo.bar";
    source.template_length = sizeof("call foo.bar") - 1U;
    program.file_asms = &file;
    program.file_asm_count = 1U;
    program.inline_asms = &source;
    program.inline_asm_count = 1U;
    CHECK(!minic_inline_source_has_opaque_asm_reference(&program, &function), 30);
    file.text = "call foo\n";
    file.length = sizeof("call foo\n") - 1U;
    CHECK(minic_inline_source_has_opaque_asm_reference(&program, &function), 31);
    file.text = "call foobar\n";
    file.length = sizeof("call foobar\n") - 1U;
    source.template_text = "mov foo, %rax";
    source.template_length = sizeof("mov foo, %rax") - 1U;
    CHECK(minic_inline_source_has_opaque_asm_reference(&program, &function), 32);
    CHECK(minic_inline_source_has_opaque_asm_reference(NULL, &function), 33);
    return 0;
}

int main(void) {
    int result = test_call_plan();
    if (result == 0) result = test_opaque_asm_symbol_identity();
    if (result == 0) result = test_variant_index();
    if (result == 0) result = test_producer_to_core_catalog();
    if (result != 0) {
        fprintf(stderr, "P43_INLINE_CALL_PLAN_IDENTITY=FAIL test=%d\n", result);
        return result;
    }
    puts("P43_INLINE_CALL_PLAN_IDENTITY=PASS canonical_source=PASS clone_appends=PASS asm_token_identity=PASS variant_index=PASS producer_to_core=PASS");
    return 0;
}
