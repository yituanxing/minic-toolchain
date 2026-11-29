#include "compiler/inline_specialize_internal.h"
#include "frontend/function_body.h"
#include "core/symbol_identity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Reuse Core's whole-assembler-token identity proof: a substring in a
 * longer symbol is not a live reference to this inline function. */
static bool minic_program_has_opaque_asm_symbol(const MinicC0Program *program,
                                         const char *name, size_t name_length) {
    size_t index;
    if (program == NULL || name == NULL || name_length == 0U)
        return true;
    for (index = 0U; index < program->file_asm_count; ++index) {
        const MinicFileAsm *source_asm = &program->file_asms[index];
        if (minic_core_asm_token_mentions_symbol(
                source_asm->text, source_asm->length, name, name_length))
            return true;
    }
    for (index = 0U; index < program->inline_asm_count; ++index) {
        const MinicInlineAsm *source_asm = &program->inline_asms[index];
        if (minic_core_asm_token_mentions_symbol(
                source_asm->template_text, source_asm->template_length, name, name_length))
            return true;
    }
    return false;
}

bool minic_inline_source_has_opaque_asm_reference(
    const MinicC0Program *program, const MinicFunction *source) {
    if (source == NULL) return true;
    return minic_program_has_opaque_asm_symbol(
        program, source->name, source->name_length);
}

/* The only immutable post-discovery source-to-clone catalog.
 * This is not a shared ExpressionId to chosen callee map: Core retains
 * the complete caller-specific argument fact proof before selecting. */
bool minic_inline_variant_index_build(
    const MinicC0Program *program, MinicInlineVariantIndex *index) {
    size_t count, i, *offsets = NULL, *cursors = NULL;
    MinicFunctionId *variants = NULL;
    if (program == NULL || index == NULL || index->program != NULL ||
        index->offsets != NULL || index->variants != NULL ||
        index->function_count != 0U ||
        (program->function_count != 0U && program->functions == NULL))
        return false;
    count = program->function_count;
    if (count == SIZE_MAX ||
        count + 1U > SIZE_MAX / sizeof(*offsets) ||
        count > SIZE_MAX / sizeof(*cursors))
        return false;
    offsets = (size_t *)calloc(count + 1U, sizeof(*offsets));
    if (offsets == NULL) return false;
    for (i = 0U; i < count; ++i) {
        const MinicFunction *fn = &program->functions[i];
        MinicFunctionId source = fn->specialization_source;
        if (!fn->is_integer_specialization) continue;
        if (source >= count || source == i ||
            program->functions[source].is_integer_specialization ||
            offsets[source + 1U] == SIZE_MAX)
            goto failed;
        ++offsets[source + 1U];
    }
    for (i = 1U; i <= count; ++i) {
        if (offsets[i] > SIZE_MAX - offsets[i - 1U]) goto failed;
        offsets[i] += offsets[i - 1U];
    }
    if (offsets[count] > SIZE_MAX / sizeof(*variants)) goto failed;
    if (offsets[count] != 0U) {
        variants = (MinicFunctionId *)malloc(offsets[count] * sizeof(*variants));
        if (variants == NULL) goto failed;
    }
    if (count != 0U) {
        cursors = (size_t *)malloc(count * sizeof(*cursors));
        if (cursors == NULL) goto failed;
        (void)memcpy(cursors, offsets, count * sizeof(*cursors));
    }
    for (i = 0U; i < count; ++i) {
        const MinicFunction *fn = &program->functions[i];
        if (fn->is_integer_specialization)
            variants[cursors[fn->specialization_source]++] = (MinicFunctionId)i;
    }
    free(cursors);
    index->program = program;
    index->function_count = count;
    index->offsets = offsets;
    index->variants = variants;
    return true;
failed:
    free(cursors);
    free(variants);
    free(offsets);
    return false;
}

bool minic_inline_variant_index_range(
    const MinicInlineVariantIndex *index, const MinicC0Program *program,
    MinicFunctionId source_id, const MinicFunctionId **variants,
    size_t *count) {
    size_t first, last;
    if (index == NULL || program == NULL || variants == NULL || count == NULL ||
        index->program != program ||
        index->function_count != program->function_count ||
        index->offsets == NULL || source_id >= index->function_count)
        return false;
    first = index->offsets[source_id];
    last = index->offsets[source_id + 1U];
    if (last < first || (last != first && index->variants == NULL)) return false;
    *variants = last == first ? NULL : &index->variants[first];
    *count = last - first;
    return true;
}

void minic_inline_variant_index_destroy(MinicInlineVariantIndex *index) {
    if (index == NULL) return;
    free(index->offsets);
    free(index->variants);
    (void)memset(index, 0, sizeof(*index));
}

bool minic_inline_call_plan_initialize(
    MinicInlineCallPlan *plan, const MinicC0Program *program) {
    size_t i, count;
    MinicFunctionId *heads = NULL, *tails = NULL;
    if (plan == NULL || program == NULL || plan->program != NULL ||
        plan->selected != NULL || plan->selected_count != 0U ||
        plan->source_owners != NULL || plan->source_owner_count != 0U ||
        plan->source_function_limit != 0U ||
        plan->variant_heads != NULL || plan->variant_tails != NULL ||
        plan->variant_next != NULL || plan->variant_source_count != 0U ||
        plan->variant_count != 0U || plan->variant_capacity != 0U ||
        (program->function_count != 0U && program->functions == NULL))
        return false;
    count = program->function_count;
    if (count > SIZE_MAX / sizeof(*heads)) return false;
    if (count != 0U) {
        heads = (MinicFunctionId *)malloc(count * sizeof(*heads));
        tails = (MinicFunctionId *)malloc(count * sizeof(*tails));
        if (heads == NULL || tails == NULL) {
            free(heads);
            free(tails);
            return false;
        }
        for (i = 0U; i < count; ++i) {
            if (program->functions[i].is_integer_specialization) {
                free(heads);
                free(tails);
                return false; /* Clone production has already begun. */
            }
            heads[i] = tails[i] = MINIC_FUNCTION_INVALID;
        }
    }
    plan->variant_heads = heads;
    plan->variant_tails = tails;
    plan->variant_source_count = count;
    plan->program = program;
    return true;
}

MinicFunctionId minic_inline_call_plan_get(
    const MinicInlineCallPlan *plan, MinicExpressionId expression_id) {
    const MinicC0Program *program;
    if (plan == NULL || (program = plan->program) == NULL ||
        expression_id >= program->expression_count ||
        program->expressions[expression_id].kind != MINIC_EXPRESSION_CALL)
        return MINIC_FUNCTION_INVALID;
    if (expression_id < plan->selected_count)
        return plan->selected[expression_id];
    /* A newly appended expression has never been specialized. The AST is
     * canonical and can safely supply its original target without copying. */
    return program->expressions[expression_id].value.call.function_id;
}

bool minic_inline_call_plan_set(
    MinicInlineCallPlan *plan, MinicExpressionId expression_id,
    MinicFunctionId function_id) {
    const MinicC0Program *program;
    size_t i, wanted_count;
    MinicFunctionId *selected;
    if (plan == NULL || (program = plan->program) == NULL ||
        expression_id >= program->expression_count ||
        program->expressions[expression_id].kind != MINIC_EXPRESSION_CALL ||
        function_id >= program->function_count ||
        expression_id == SIZE_MAX)
        return false;
    if (expression_id >= plan->selected_count) {
        wanted_count = (size_t)expression_id + 1U;
        if (wanted_count > SIZE_MAX / sizeof(*selected))
            return false;
        /* Realloc never commits partial state on OOM. Initialize every
         * unplanned earlier ID from the canonical arena, which may itself
         * have moved while new clones were appended. */
        selected = realloc(plan->selected, wanted_count * sizeof(*selected));
        if (selected == NULL) return false;
        for (i = plan->selected_count; i < wanted_count; ++i)
            selected[i] = program->expressions[i].kind == MINIC_EXPRESSION_CALL
                ? program->expressions[i].value.call.function_id
                : MINIC_FUNCTION_INVALID;
        plan->selected = selected;
        plan->selected_count = wanted_count;
    }
    plan->selected[expression_id] = function_id;
    return true;
}

void minic_inline_call_plan_destroy(MinicInlineCallPlan *plan) {
    if (plan == NULL) return;
    free(plan->selected);
    free(plan->source_owners);
    free(plan->variant_heads);
    free(plan->variant_tails);
    free(plan->variant_next);
    (void)memset(plan, 0, sizeof(*plan));
}

bool minic_inline_call_plan_register_variant(
    MinicInlineCallPlan *plan, MinicFunctionId source_id,
    MinicFunctionId clone_id) {
    const MinicC0Program *program;
    const MinicFunction *function;
    MinicFunctionId *next;
    size_t capacity;
    if (plan == NULL || (program = plan->program) == NULL ||
        source_id >= plan->variant_source_count ||
        plan->variant_heads == NULL || plan->variant_tails == NULL ||
        plan->variant_source_count > SIZE_MAX - plan->variant_count - 1U ||
        clone_id != plan->variant_source_count + plan->variant_count ||
        program->function_count != clone_id + 1U)
        return false;
    function = &program->functions[clone_id];
    if (!function->is_integer_specialization ||
        function->specialization_source != source_id ||
        program->functions[source_id].is_integer_specialization)
        return false;
    if (plan->variant_count == plan->variant_capacity) {
        capacity = plan->variant_capacity == 0U ? 16U :
            plan->variant_capacity > SIZE_MAX / 2U
                ? plan->variant_count + 1U : plan->variant_capacity * 2U;
        if (capacity > SIZE_MAX / sizeof(*next)) return false;
        next = (MinicFunctionId *)realloc(
            plan->variant_next, capacity * sizeof(*next));
        if (next == NULL) return false;
        plan->variant_next = next;
        plan->variant_capacity = capacity;
    }
    plan->variant_next[plan->variant_count] = MINIC_FUNCTION_INVALID;
    if (plan->variant_heads[source_id] == MINIC_FUNCTION_INVALID) {
        plan->variant_heads[source_id] = clone_id;
    } else {
        const MinicFunctionId tail = plan->variant_tails[source_id];
        if (tail < plan->variant_source_count ||
            tail >= clone_id)
            return false;
        plan->variant_next[tail - plan->variant_source_count] = clone_id;
    }
    plan->variant_tails[source_id] = clone_id;
    ++plan->variant_count;
    return true;
}

/* Publication is transactional: Core only receives a fully checked frozen
 * map built from the producer's append ledger, never a second O(all clones)
 * scan. Source->clone identities and source CALL IDs have separate owners. */
bool minic_inline_variant_index_publish(
    const MinicInlineCallPlan *plan, MinicInlineVariantIndex *index) {
    const MinicC0Program *program;
    size_t count, source, cursor = 0U, *offsets = NULL;
    MinicFunctionId *variants = NULL;
    if (plan == NULL || (program = plan->program) == NULL ||
        index == NULL || index->program != NULL || index->offsets != NULL ||
        index->variants != NULL || index->function_count != 0U ||
        plan->variant_source_count > SIZE_MAX - plan->variant_count ||
        program->function_count !=
            plan->variant_source_count + plan->variant_count)
        return false;
    count = program->function_count;
    if (count == SIZE_MAX || count + 1U > SIZE_MAX / sizeof(*offsets) ||
        plan->variant_count > SIZE_MAX / sizeof(*variants))
        return false;
    offsets = (size_t *)calloc(count + 1U, sizeof(*offsets));
    if (offsets == NULL) return false;
    if (plan->variant_count != 0U) {
        variants = (MinicFunctionId *)malloc(
            plan->variant_count * sizeof(*variants));
        if (variants == NULL) goto failed;
    }
    for (source = 0U; source < plan->variant_source_count; ++source) {
        MinicFunctionId candidate = plan->variant_heads[source];
        MinicFunctionId previous = MINIC_FUNCTION_INVALID;
        while (candidate != MINIC_FUNCTION_INVALID) {
            const MinicFunction *fn;
            if (cursor >= plan->variant_count ||
                candidate < plan->variant_source_count ||
                candidate >= count ||
                (previous != MINIC_FUNCTION_INVALID && candidate <= previous))
                goto failed;
            fn = &program->functions[candidate];
            if (!fn->is_integer_specialization ||
                fn->specialization_source != source)
                goto failed;
            variants[cursor++] = candidate;
            previous = candidate;
            candidate = plan->variant_next[
                candidate - plan->variant_source_count];
        }
        if (plan->variant_tails[source] != previous) goto failed;
        offsets[source + 1U] = cursor;
    }
    if (cursor != plan->variant_count) goto failed;
    for (source = plan->variant_source_count; source < count; ++source)
        offsets[source + 1U] = cursor;
    index->program = program;
    index->function_count = count;
    index->offsets = offsets;
    index->variants = variants;
    return true;
failed:
    free(variants);
    free(offsets);
    return false;
}

/* The canonical FunctionBody graph is immutable throughout the three inline
 * specialization passes.  Their generated functions are marked specialized
 * and borrow existing bodies; appended symbolic expressions do not become
 * children of canonical source bodies.  This snapshot therefore needs one
 * verified owner walk, not a full traversal for every direct/transitive pass.
 * Unknown and ambiguous ownership is normalized to INVALID so a later clone
 * count cannot accidentally turn the old ambiguity sentinel into an owner.
 * If a future producer adds an ordinary function, use the original oracle. */
bool minic_inline_call_plan_copy_source_owners(
    MinicInlineCallPlan *plan, size_t function_limit,
    MinicFunctionId *owners, size_t owner_count) {
    const MinicC0Program *program;
    size_t i;
    if (plan == NULL || (program = plan->program) == NULL ||
        (owner_count != 0U && owners == NULL) ||
        owner_count != program->expression_count ||
        function_limit > program->function_count)
        return false;
    if (plan->source_owners != NULL &&
        function_limit >= plan->source_function_limit &&
        owner_count >= plan->source_owner_count) {
        bool source_prefix_stable = true;
        for (i = plan->source_function_limit; i < function_limit; ++i) {
            if (!program->functions[i].is_integer_specialization) {
                source_prefix_stable = false;
                break;
            }
        }
        if (source_prefix_stable) {
            (void)memcpy(owners, plan->source_owners,
                         plan->source_owner_count * sizeof(*owners));
            for (i = plan->source_owner_count; i < owner_count; ++i)
                owners[i] = MINIC_FUNCTION_INVALID;
            return true;
        }
    }
    if (!minic_perf_program_build_expression_source_owners(
            program, function_limit, owners, owner_count))
        return false;
    /* Optional cache: OOM must retain exactly the old verified owner result. */
    if (plan->source_owners == NULL && owner_count != 0U &&
        owner_count <= SIZE_MAX / sizeof(*owners)) {
        MinicFunctionId *snapshot = malloc(owner_count * sizeof(*owners));
        if (snapshot != NULL) {
            for (i = 0U; i < owner_count; ++i)
                snapshot[i] = owners[i] < function_limit
                    ? owners[i] : MINIC_FUNCTION_INVALID;
            plan->source_owners = snapshot;
            plan->source_owner_count = owner_count;
            plan->source_function_limit = function_limit;
        }
    }
    return true;
}

bool minic_inline_spec_resolve_call(
    const MinicInlineCallPlan *plan, MinicExpressionId expression_id,
    size_t source_limit, MinicFunctionId *current_id, MinicFunctionId *source_id,
    MinicFunction *current, MinicFunction *source) {
    const MinicC0Program *program;
    const MinicExpression *call;
    if (plan == NULL || (program = plan->program) == NULL ||
        current_id == NULL || source_id == NULL || current == NULL || source == NULL ||
        source_limit > program->function_count)
        return false;
    *current_id = minic_inline_call_plan_get(plan, expression_id);
    if (*current_id >= program->function_count) return false;
    *current = program->functions[*current_id];
    *source_id = current->is_integer_specialization
        ? current->specialization_source : *current_id;
    if (*source_id >= source_limit) return false;
    *source = program->functions[*source_id];
    call = &program->expressions[expression_id];
    return source->is_defined && source->is_internal && source->is_inline &&
           !source->is_variadic && source->alias_target == MINIC_FUNCTION_INVALID &&
           source->parameter_count != 0U &&
           source->parameter_count == call->value.call.argument_count;
}

void minic_inline_spec_key_clear(MinicInlineSpecializationKey *key) {
    size_t i;
    if (key == NULL) return;
    (void)memset(key, 0, sizeof(*key));
    for (i = 0U; i < MINIC_MAX_FUNCTION_PARAMETERS; ++i)
        key->symbolic_expression[i] = MINIC_EXPRESSION_INVALID;
}

bool minic_inline_spec_key_from_function(
    MinicInlineSpecializationKey *key, const MinicFunction *function,
    size_t parameter_count) {
    size_t i;
    if (key == NULL || parameter_count > MINIC_MAX_FUNCTION_PARAMETERS)
        return false;
    minic_inline_spec_key_clear(key);
    if (function == NULL || !function->is_integer_specialization)
        return true;
    if (function->parameter_count < parameter_count) return false;
    for (i = 0U; i < parameter_count; ++i) {
        key->integer_known[i] = function->specialization_integer_known[i];
        key->integer_bits[i] = function->specialization_integer_bits[i];
        key->symbolic_known[i] = function->specialization_symbolic_known[i];
        key->symbolic_expression[i] = function->specialization_symbolic_known[i]
            ? function->specialization_symbolic_expression[i]
            : MINIC_EXPRESSION_INVALID;
        key->boolean_range_known[i] =
            function->specialization_boolean_range_known[i];
    }
    return true;
}

bool minic_inline_spec_section_matches(
    const MinicFunction *candidate, const MinicFunction *source,
    const MinicFunction *caller) {
    const MinicFunction *owner;
    const char *wanted;
    size_t length;
    if (candidate == NULL || source == NULL) return false;
    owner = source->section_name != NULL ? source : caller;
    wanted = owner != NULL ? owner->section_name : NULL;
    length = wanted != NULL ? owner->section_name_length : 0U;
    if ((candidate->section_name == NULL) != (wanted == NULL) ||
        candidate->section_name_length != length) return false;
    return wanted == NULL || memcmp(candidate->section_name, wanted, length) == 0;
}

bool minic_inline_spec_sections_present(const MinicC0Program *program) {
    size_t i;
    if (program == NULL) return false;
    for (i = 0U; i < program->function_count; ++i)
        if (program->functions[i].section_name != NULL) return true;
    return false;
}

bool minic_inline_spec_key_matches(
    const MinicFunction *candidate, const MinicFunction *source,
    const MinicFunction *caller, MinicFunctionId source_id,
    const MinicInlineSpecializationKey *key, unsigned int fact_mask,
    size_t parameter_count) {
    size_t i;
    if (candidate == NULL || source == NULL || key == NULL ||
        parameter_count > MINIC_MAX_FUNCTION_PARAMETERS ||
        (fact_mask & ~(unsigned int)MINIC_INLINE_SPEC_FACT_ALL) != 0U ||
        !candidate->is_integer_specialization ||
        candidate->specialization_source != source_id ||
        candidate->parameter_count != parameter_count ||
        !minic_inline_spec_section_matches(candidate, source, caller))
        return false;
    for (i = 0U; i < parameter_count; ++i) {
        if ((fact_mask & MINIC_INLINE_SPEC_FACT_INTEGER) != 0U &&
            (candidate->specialization_integer_known[i] != key->integer_known[i] ||
             (key->integer_known[i] &&
              candidate->specialization_integer_bits[i] != key->integer_bits[i])))
            return false;
        if ((fact_mask & MINIC_INLINE_SPEC_FACT_SYMBOLIC) != 0U &&
            (candidate->specialization_symbolic_known[i] != key->symbolic_known[i] ||
             (key->symbolic_known[i] &&
              candidate->specialization_symbolic_expression[i] !=
                  key->symbolic_expression[i])))
            return false;
        if ((fact_mask & MINIC_INLINE_SPEC_FACT_BOOLEAN) != 0U &&
            candidate->specialization_boolean_range_known[i] !=
                key->boolean_range_known[i])
            return false;
    }
    return true;
}

MinicFunctionId minic_inline_spec_find_variant(
    const MinicInlineCallPlan *plan, const MinicFunction *source,
    const MinicFunction *caller, MinicFunctionId source_id,
    const MinicInlineSpecializationKey *key, unsigned int fact_mask,
    size_t first_index) {
    const MinicC0Program *program;
    MinicFunctionId candidate;
    if (plan == NULL || (program = plan->program) == NULL ||
        source == NULL || key == NULL ||
        first_index > program->function_count ||
        source_id >= plan->variant_source_count ||
        source->parameter_count > MINIC_MAX_FUNCTION_PARAMETERS ||
        plan->variant_heads == NULL)
        return MINIC_FUNCTION_INVALID;
    candidate = plan->variant_heads[source_id];
    while (candidate != MINIC_FUNCTION_INVALID) {
        if (candidate >= program->function_count ||
            candidate < plan->variant_source_count ||
            candidate - plan->variant_source_count >= plan->variant_count)
            return MINIC_FUNCTION_INVALID;
        if (candidate >= first_index &&
            minic_inline_spec_key_matches(
                &program->functions[candidate], source, caller, source_id,
                key, fact_mask, source->parameter_count))
            return candidate;
        candidate = plan->variant_next[
            candidate - plan->variant_source_count];
    }
    return MINIC_FUNCTION_INVALID;
}

void minic_inline_initial_owners_destroy(MinicInlineInitialOwners *owners) {
    if (owners == NULL) return;
    free(owners->owners);
    (void)memset(owners, 0, sizeof(*owners));
}

bool minic_inline_initial_owners_build(
    const MinicC0Program *program, size_t function_limit,
    MinicInlineCallPlan *call_plan,
    MinicInlineInitialOwners *owners) {
    MinicFunctionId *data;
    if (program == NULL || owners == NULL || owners->owners != NULL ||
        owners->ready || owners->expression_count != 0U ||
        function_limit > program->function_count)
        return false;
    owners->function_limit = function_limit;
    owners->expression_count = program->expression_count;
    if (!minic_inline_spec_sections_present(program) ||
        program->expression_count == 0U) return true;
    if (program->expression_count > SIZE_MAX / sizeof(*data)) return false;
    data = malloc(program->expression_count * sizeof(*data));
    if (data == NULL) return false;
    if (!minic_inline_call_plan_copy_source_owners(
            call_plan, function_limit, data, program->expression_count)) {
        free(data);
        return false;
    }
    owners->owners = data;
    owners->ready = true;
    return true;
}

MinicFunctionId minic_inline_initial_owners_get(
    const MinicInlineInitialOwners *owners, size_t expression_index) {
    MinicFunctionId owner;
    if (owners == NULL || !owners->ready || owners->owners == NULL ||
        expression_index >= owners->expression_count)
        return MINIC_FUNCTION_INVALID;
    /* The ownership oracle represents ambiguity with a numerical sentinel.
     * A later clone append may make that number look like a live FunctionId;
     * only canonical source IDs below the captured limit are authoritative. */
    owner = owners->owners[expression_index];
    return owner < owners->function_limit ? owner : MINIC_FUNCTION_INVALID;
}

void minic_inline_call_worklist_destroy(MinicInlineCallWorklist *worklist) {
    if (worklist == NULL) return;
    free(worklist->offsets);
    free(worklist->calls);
    free(worklist->valid_counts);
    (void)memset(worklist, 0, sizeof(*worklist));
}

bool minic_inline_call_worklist_build(
    const MinicC0Program *program, size_t source_function_limit,
    MinicInlineCallPlan *call_plan,
    MinicInlineCallWorklist *worklist) {
    MinicFunctionId *owners = NULL;
    size_t *offsets = NULL, *calls = NULL, *writes = NULL;
    size_t *valid_counts = NULL;
    size_t expression_count, i, n;
    if (program == NULL || worklist == NULL || worklist->program != NULL ||
        worklist->offsets != NULL || worklist->calls != NULL ||
        worklist->valid_counts != NULL ||
        worklist->ready || source_function_limit > program->function_count)
        return false;
    worklist->program = program;
    expression_count = program->expression_count;
    worklist->snapshot_expression_count = expression_count;
    worklist->source_function_limit = source_function_limit;
    /* Index allocation is optional. The live full-scan fallback below still
     * discovers all calls if ownership cannot be established or memory runs
     * out. Building it cannot change whether legal C is accepted. */
    if (expression_count == 0U ||
        expression_count > SIZE_MAX / sizeof(*owners) ||
        expression_count > SIZE_MAX / sizeof(*calls) ||
        source_function_limit > SIZE_MAX / sizeof(*offsets) - 2U)
        return true;
    n = source_function_limit;
    owners = malloc(expression_count * sizeof(*owners));
    if (owners == NULL ||
        !minic_inline_call_plan_copy_source_owners(
            call_plan, n, owners, expression_count)) goto fallback;
    worklist->owner_ready = true;
    offsets = calloc(n + 2U, sizeof(*offsets));
    calls = malloc(expression_count * sizeof(*calls));
    writes = malloc((n + 1U) * sizeof(*writes));
    valid_counts = calloc(n + 1U, sizeof(*valid_counts));
    if (offsets == NULL || calls == NULL || writes == NULL ||
        valid_counts == NULL) goto fallback;
    for (i = 0U; i < expression_count; ++i) {
        if (program->expressions[i].kind == MINIC_EXPRESSION_CALL) {
            MinicFunctionId owner = owners[i];
            size_t bucket = owner < n ? (size_t)owner : n;
            ++offsets[bucket + 1U];
            ++worklist->call_count;
            if (program->expressions[i].value.call.function_id !=
                MINIC_FUNCTION_INVALID) {
                ++valid_counts[bucket];
                ++worklist->valid_call_count;
            }
        }
    }
    for (i = 0U; i < n + 1U; ++i) offsets[i + 1U] += offsets[i];
    (void)memcpy(writes, offsets, (n + 1U) * sizeof(*writes));
    for (i = 0U; i < expression_count; ++i) {
        if (program->expressions[i].kind == MINIC_EXPRESSION_CALL) {
            MinicFunctionId owner = owners[i];
            size_t bucket = owner < n ? (size_t)owner : n;
            calls[writes[bucket]++] = i;
        }
    }
    worklist->offsets = offsets;
    worklist->calls = calls;
    worklist->valid_counts = valid_counts;
    worklist->ready = true;
    free(writes);
    free(owners);
    return true;
fallback:
    free(writes);
    free(calls);
    free(offsets);
    free(valid_counts);
    free(owners);
    worklist->call_count = 0U;
    worklist->valid_call_count = 0U;
    worklist->owner_ready = false;
    return true;
}

void minic_inline_call_cursor_begin(
    const MinicInlineCallWorklist *worklist,
    MinicFunctionId canonical_source_id, MinicInlineCallCursor *cursor) {
    size_t n;
    if (cursor == NULL) return;
    (void)memset(cursor, 0, sizeof(*cursor));
    cursor->worklist = worklist;
    if (worklist == NULL || !worklist->ready) return;
    n = worklist->source_function_limit;
    cursor->common_cursor = worklist->offsets[n];
    cursor->common_end = worklist->offsets[n + 1U];
    if (canonical_source_id < n) {
        cursor->own_cursor = worklist->offsets[canonical_source_id];
        cursor->own_end = worklist->offsets[canonical_source_id + 1U];
    }
    cursor->late_cursor = worklist->snapshot_expression_count;
    cursor->skipped_other_owner = worklist->valid_call_count -
        worklist->valid_counts[n] -
        (canonical_source_id < n
            ? worklist->valid_counts[canonical_source_id] : 0U);
}

bool minic_inline_call_cursor_next(
    MinicInlineCallCursor *cursor, const MinicC0Program *program,
    MinicExpressionId *expression_id) {
    const MinicInlineCallWorklist *worklist;
    if (cursor == NULL || program == NULL || expression_id == NULL ||
        (worklist = cursor->worklist) == NULL || worklist->program != program)
        return false;
    if (worklist->ready &&
        program->expression_count >= worklist->snapshot_expression_count) {
        if (cursor->own_cursor < cursor->own_end ||
            cursor->common_cursor < cursor->common_end) {
            if (cursor->common_cursor == cursor->common_end ||
                (cursor->own_cursor < cursor->own_end &&
                 worklist->calls[cursor->own_cursor] <
                     worklist->calls[cursor->common_cursor]))
                *expression_id = worklist->calls[cursor->own_cursor++];
            else
                *expression_id = worklist->calls[cursor->common_cursor++];
            return true;
        }
        while (cursor->late_cursor < program->expression_count) {
            size_t i = cursor->late_cursor++;
            if (program->expressions[i].kind == MINIC_EXPRESSION_CALL) {
                *expression_id = i;
                return true;
            }
        }
        return false;
    }
    while (cursor->full_cursor < program->expression_count) {
        size_t i = cursor->full_cursor++;
        if (program->expressions[i].kind == MINIC_EXPRESSION_CALL) {
            *expression_id = i;
            return true;
        }
    }
    return false;
}
