#include "mir_internal.h"

#include <stdlib.h>
#include <string.h>

static bool mr_specialize_union_generic_param(MirBuildContext *build,
                                              const char *union_name,
                                              size_t variant_index,
                                              CheckedType payload_type,
                                              CalyndaRtTypeDescriptor *type_desc,
                                              AstSourceSpan source_span) {
    size_t d;

    if (!build || !build->hir_program || !type_desc || !type_desc->generic_param_tags) {
        return true;
    }
    for (d = 0; d < build->hir_program->top_level_count; d++) {
        const HirTopLevelDecl *decl = build->hir_program->top_level_decls[d];
        const CheckedType *variant_type;
        size_t g;

        if (decl->kind != HIR_TOP_LEVEL_UNION || !decl->as.union_decl.name ||
            strcmp(decl->as.union_decl.name, union_name) != 0) {
            continue;
        }
        if (variant_index >= decl->as.union_decl.variant_count) {
            break;
        }
        variant_type = &decl->as.union_decl.variants[variant_index].payload_type;
        if ((variant_type->kind != CHECKED_TYPE_TYPE_PARAM &&
             variant_type->kind != CHECKED_TYPE_NAMED) ||
            !variant_type->name) {
            if (type_desc->generic_param_count == 1) {
                ((CalyndaRtTypeTag *)type_desc->generic_param_tags)[0] =
                    mr_checked_type_to_runtime_tag(payload_type);
            }
            return true;
        }
        for (g = 0; g < decl->as.union_decl.generic_param_count; g++) {
            if (decl->as.union_decl.generic_params[g] &&
                strcmp(decl->as.union_decl.generic_params[g], variant_type->name) == 0) {
                ((CalyndaRtTypeTag *)type_desc->generic_param_tags)[g] =
                    mr_checked_type_to_runtime_tag(payload_type);
                return true;
            }
        }
        if (type_desc->generic_param_count == 1) {
            ((CalyndaRtTypeTag *)type_desc->generic_param_tags)[0] =
                mr_checked_type_to_runtime_tag(payload_type);
            return true;
        }
        break;
    }

    mr_set_error(build, source_span, NULL,
                 "Internal error: union generic payload metadata '%s' could not be specialized.",
                 union_name ? union_name : "?");
    return false;
}

bool mr_lower_call_expression(MirUnitBuildContext *context,
                              const HirExpression *expression,
                              MirValue *value) {
    MirInstruction instruction;
    size_t i;

    /* Payload union variant constructor: Option.Some(42) → union_new */
    {
        const char *call_union_name = NULL;
        const char *call_variant_name = NULL;

        if (mr_is_union_variant_call(expression, &call_union_name, &call_variant_name)) {
            size_t call_variant_index = 0;
            size_t call_variant_count = 0;

            if (!mr_find_hir_union_variant(context->build, call_union_name, call_variant_name,
                                        &call_variant_index, &call_variant_count)) {
                mr_set_error(context->build,
                              expression->source_span,
                              NULL,
                              "Internal error: union variant '%s.%s' not found in HIR.",
                              call_union_name, call_variant_name);
                return false;
            }

            memset(&instruction, 0, sizeof(instruction));
            instruction.as.union_new.dest_temp = context->unit->next_temp_index++;
            instruction.as.union_new.variant_index = call_variant_index;
            instruction.as.union_new.has_payload = (expression->as.call.argument_count > 0);

            if (!mr_init_union_new_instruction(context->build,
                                               &instruction,
                                               call_union_name,
                                               expression->source_span)) {
                mr_instruction_free(&instruction);
                return false;
            }

            if (instruction.as.union_new.has_payload) {
                if (!mr_lower_expression(context,
                                      expression->as.call.arguments[0],
                                      &instruction.as.union_new.payload)) {
                    mr_instruction_free(&instruction);
                    return false;
                }
                if (instruction.as.union_new.variant_index <
                        instruction.as.union_new.type_desc.variant_count &&
                    instruction.as.union_new.type_desc.variant_payload_tags) {
                    ((CalyndaRtTypeTag *)instruction.as.union_new.type_desc.variant_payload_tags)
                        [instruction.as.union_new.variant_index] =
                            mr_checked_type_to_runtime_tag(
                                instruction.as.union_new.payload.type);
                    if (!mr_specialize_union_generic_param(context->build,
                                                           call_union_name,
                                                           instruction.as.union_new.variant_index,
                                                           instruction.as.union_new.payload.type,
                                                           &instruction.as.union_new.type_desc,
                                                           expression->source_span)) {
                        mr_instruction_free(&instruction);
                        return false;
                    }
                }
            } else {
                memset(&instruction.as.union_new.payload, 0, sizeof(MirValue));
            }

            if (!mr_current_block(context) ||
                !mr_append_instruction(mr_current_block(context), instruction)) {
                mr_instruction_free(&instruction);
                mr_set_error(context->build,
                              expression->source_span,
                              NULL,
                              "Out of memory while lowering MIR union variant call.");
                return false;
            }

            value->kind = MIR_VALUE_TEMP;
            value->type = expression->type;
            value->as.temp_index = instruction.as.union_new.dest_temp;
            return true;
        }
    }

    memset(&instruction, 0, sizeof(instruction));
    instruction.kind = MIR_INSTR_CALL;
    {
        /* Detect NLR arguments (|var closures or return-as-arg) */
        bool has_nlr = false;
        size_t n_args = expression->as.call.argument_count;
        size_t *nlr_retval_locals = NULL;
        size_t nlr_slot_local = 0;

        for (i = 0; i < n_args && !has_nlr; i++) {
            const HirExpression *a = expression->as.call.arguments[i];
            if (a->kind == HIR_EXPR_NONLOCAL_RETURN ||
                (a->kind == HIR_EXPR_LAMBDA && a->as.lambda.is_nlr_block)) {
                has_nlr = true;
            }
        }

        if (has_nlr) {
            MirInstruction push_call;
            MirValue slot_ptr_temp;
            CheckedType ext_type = mr_nlr_external_type();

            /* Allocate per-arg retval local index array (sentinel = (size_t)-1) */
            nlr_retval_locals = calloc(n_args, sizeof(*nlr_retval_locals));
            if (!nlr_retval_locals) {
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering NLR call.");
                return false;
            }
            memset(nlr_retval_locals, 0xFF, n_args * sizeof(*nlr_retval_locals));

            /* Pre-evaluate NONLOCAL_RETURN values into synthetic locals */
            for (i = 0; i < n_args; i++) {
                const HirExpression *a = expression->as.call.arguments[i];
                if (a->kind == HIR_EXPR_NONLOCAL_RETURN && a->as.nonlocal_return_value) {
                    MirValue retval;
                    size_t retval_local;
                    if (!mr_lower_expression(context, a->as.nonlocal_return_value, &retval) ||
                        !mr_append_synthetic_local(context, "nlrv", retval.type,
                                                   a->source_span, &retval_local) ||
                        !mr_append_store_local_instruction(context, retval_local,
                                                           retval, a->source_span)) {
                        free(nlr_retval_locals);
                        return false;
                    }
                    nlr_retval_locals[i] = retval_local;
                }
            }

            /* Emit: temp_slot_ptr = call __calynda_rt_nlr_push() */
            memset(&push_call, 0, sizeof(push_call));
            push_call.kind = MIR_INSTR_CALL;
            if (!mr_value_from_global(context->build, "__calynda_rt_nlr_push",
                                      ext_type, &push_call.as.call.callee)) {
                free(nlr_retval_locals);
                return false;
            }
            push_call.as.call.has_result = true;
            push_call.as.call.dest_temp = context->unit->next_temp_index++;
            if (!mr_current_block(context) ||
                !mr_append_instruction(mr_current_block(context), push_call)) {
                mr_instruction_free(&push_call);
                free(nlr_retval_locals);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering NLR push call.");
                return false;
            }
            memset(&slot_ptr_temp, 0, sizeof(slot_ptr_temp));
            slot_ptr_temp.kind = MIR_VALUE_TEMP;
            slot_ptr_temp.type = ext_type;
            slot_ptr_temp.as.temp_index = push_call.as.call.dest_temp;
            if (!mr_append_synthetic_local(context, "nlrs", ext_type,
                                           expression->source_span, &nlr_slot_local) ||
                !mr_append_store_local_instruction(context, nlr_slot_local,
                                                   slot_ptr_temp, expression->source_span)) {
                free(nlr_retval_locals);
                return false;
            }
        }

        if (!mr_lower_callee(context, expression->as.call.callee, &instruction.as.call.callee)) {
            free(nlr_retval_locals);
            return false;
        }
        instruction.as.call.has_result = (expression->type.kind != CHECKED_TYPE_VOID);
        if (instruction.as.call.has_result) {
            instruction.as.call.dest_temp = context->unit->next_temp_index++;
        }
        if (n_args > 0) {
            instruction.as.call.arguments = calloc(n_args,
                                                    sizeof(*instruction.as.call.arguments));
            if (!instruction.as.call.arguments) {
                free(nlr_retval_locals);
                mr_instruction_free(&instruction);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering MIR calls.");
                return false;
            }
        }
        instruction.as.call.argument_count = n_args;

        for (i = 0; i < n_args; i++) {
            const HirExpression *a = expression->as.call.arguments[i];

            if (has_nlr && a->kind == HIR_EXPR_NONLOCAL_RETURN) {
                /* Build implicit NLR return closure for this argument */
                char nlr_unit_name[128];
                int written;
                bool has_retval = (nlr_retval_locals[i] != (size_t)-1);
                CheckedType retval_type;
                MirInstruction closure_instr;
                size_t cap_count;

                memset(&retval_type, 0, sizeof(retval_type));
                if (has_retval) {
                    retval_type = context->unit->locals[nlr_retval_locals[i]].type;
                }
                written = snprintf(nlr_unit_name, sizeof(nlr_unit_name),
                                   "%s$nlrret%zu",
                                   context->unit->name ? context->unit->name : "lambda",
                                   context->build->next_lambda_unit_index++);
                if (written < 0 || (size_t)written >= sizeof(nlr_unit_name)) {
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    mr_set_error(context->build, a->source_span, NULL,
                                 "Failed to name MIR NLR return unit.");
                    return false;
                }
                if (!mr_build_nlr_return_unit(context->build, nlr_unit_name,
                                              has_retval, retval_type, a->source_span)) {
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    return false;
                }

                /* Emit closure with [nlr_slot, retval?] captures */
                cap_count = has_retval ? 2 : 1;
                memset(&closure_instr, 0, sizeof(closure_instr));
                closure_instr.kind = MIR_INSTR_CLOSURE;
                closure_instr.as.closure.dest_temp = context->unit->next_temp_index++;
                closure_instr.as.closure.unit_name = ast_copy_text(nlr_unit_name);
                if (!closure_instr.as.closure.unit_name) {
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    mr_set_error(context->build, a->source_span, NULL,
                                 "Out of memory while lowering NLR return closure.");
                    return false;
                }
                closure_instr.as.closure.capture_count = cap_count;
                closure_instr.as.closure.captures = calloc(cap_count,
                                                            sizeof(*closure_instr.as.closure.captures));
                if (!closure_instr.as.closure.captures) {
                    mr_instruction_free(&closure_instr);
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    mr_set_error(context->build, a->source_span, NULL,
                                 "Out of memory while lowering NLR return closure captures.");
                    return false;
                }
                closure_instr.as.closure.captures[0].kind = MIR_VALUE_LOCAL;
                closure_instr.as.closure.captures[0].type = mr_nlr_external_type();
                closure_instr.as.closure.captures[0].as.local_index = nlr_slot_local;
                if (has_retval) {
                    closure_instr.as.closure.captures[1].kind = MIR_VALUE_LOCAL;
                    closure_instr.as.closure.captures[1].type = retval_type;
                    closure_instr.as.closure.captures[1].as.local_index = nlr_retval_locals[i];
                }
                if (!mr_current_block(context) ||
                    !mr_append_instruction(mr_current_block(context), closure_instr)) {
                    mr_instruction_free(&closure_instr);
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    mr_set_error(context->build, a->source_span, NULL,
                                 "Out of memory while lowering NLR return closure instruction.");
                    return false;
                }
                instruction.as.call.arguments[i].kind = MIR_VALUE_TEMP;
                instruction.as.call.arguments[i].type = a->type;
                instruction.as.call.arguments[i].as.temp_index = closure_instr.as.closure.dest_temp;

            } else if (has_nlr && a->kind == HIR_EXPR_LAMBDA && a->as.lambda.is_nlr_block) {
                /* Build explicit NLR block lambda */
                if (!mr_lower_nlr_block_lambda_expression(context, a, nlr_slot_local,
                                                          &instruction.as.call.arguments[i])) {
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    return false;
                }
            } else {
                const HirExpression *callee_expression = expression->as.call.callee;
                /* A call through an untyped value is dispatched by the
                 * runtime, which expects every argument as a dynamic value. */
                bool is_dynamic_call =
                    instruction.as.call.callee.kind != MIR_VALUE_GLOBAL &&
                    instruction.as.call.callee.type.kind == CHECKED_TYPE_EXTERNAL;

                if (!mr_lower_expression(context, a, &instruction.as.call.arguments[i]) ||
                    !mr_keep_operand_value(
                        context, a, &instruction.as.call.arguments[i],
                        mr_expressions_may_write(
                            (HirExpression *const *)expression->as.call.arguments + i + 1,
                            n_args - i - 1))) {
                    free(nlr_retval_locals);
                    mr_instruction_free(&instruction);
                    return false;
                }
                if (is_dynamic_call) {
                    CheckedType dynamic_type;

                    memset(&dynamic_type, 0, sizeof(dynamic_type));
                    dynamic_type.kind = CHECKED_TYPE_EXTERNAL;
                    if (!mr_coerce_expression_value(context, a,
                                                    &instruction.as.call.arguments[i],
                                                    dynamic_type)) {
                        free(nlr_retval_locals);
                        mr_instruction_free(&instruction);
                        return false;
                    }
                } else if (callee_expression &&
                           callee_expression->callable_signature.has_parameter_types &&
                           i < callee_expression->callable_signature.parameter_count) {
                    if (!mr_coerce_expression_value(
                            context, a, &instruction.as.call.arguments[i],
                            callee_expression->callable_signature.parameter_types[i])) {
                        free(nlr_retval_locals);
                        mr_instruction_free(&instruction);
                        return false;
                    }
                }
            }
        }

        if (!mr_current_block(context)) {
            free(nlr_retval_locals);
            mr_instruction_free(&instruction);
            mr_set_error(context->build, expression->source_span, NULL,
                         "Internal error: missing current MIR block after lowering call arguments.");
            return false;
        }
        if (!mr_append_instruction(mr_current_block(context), instruction)) {
            free(nlr_retval_locals);
            mr_instruction_free(&instruction);
            mr_set_error(context->build, expression->source_span, NULL,
                         "Out of memory while lowering MIR calls.");
            return false;
        }

        if (has_nlr) {
            /* Emit: temp_check = call __calynda_rt_nlr_check_pop(nlr_slot) */
            MirValue nlr_slot_value;
            MirInstruction check_call;
            size_t check_temp;
            size_t nlr_block_idx, continue_block_idx;
            MirBasicBlock *cur_block;
            CheckedType ext_type = mr_nlr_external_type();

            memset(&nlr_slot_value, 0, sizeof(nlr_slot_value));
            nlr_slot_value.kind = MIR_VALUE_LOCAL;
            nlr_slot_value.type = ext_type;
            nlr_slot_value.as.local_index = nlr_slot_local;

            memset(&check_call, 0, sizeof(check_call));
            check_call.kind = MIR_INSTR_CALL;
            if (!mr_value_from_global(context->build, "__calynda_rt_nlr_check_pop",
                                      ext_type, &check_call.as.call.callee)) {
                free(nlr_retval_locals);
                return false;
            }
            check_call.as.call.has_result = true;
            check_call.as.call.dest_temp = context->unit->next_temp_index++;
            check_call.as.call.argument_count = 1;
            check_call.as.call.arguments = calloc(1, sizeof(*check_call.as.call.arguments));
            if (!check_call.as.call.arguments) {
                mr_instruction_free(&check_call);
                free(nlr_retval_locals);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering NLR check call.");
                return false;
            }
            if (!mr_value_clone(context->build, &nlr_slot_value, &check_call.as.call.arguments[0])) {
                mr_instruction_free(&check_call);
                free(nlr_retval_locals);
                return false;
            }
            cur_block = mr_current_block(context);
            if (!cur_block || !mr_append_instruction(cur_block, check_call)) {
                mr_instruction_free(&check_call);
                free(nlr_retval_locals);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Out of memory while lowering NLR check call.");
                return false;
            }
            check_temp = check_call.as.call.dest_temp;

            /* Create nlr_block and continue_block */
            if (!mr_create_block(context, &nlr_block_idx) ||
                !mr_create_block(context, &continue_block_idx)) {
                free(nlr_retval_locals);
                return false;
            }

            /* Branch on check_temp */
            cur_block = mr_current_block(context);
            if (!cur_block) {
                free(nlr_retval_locals);
                mr_set_error(context->build, expression->source_span, NULL,
                             "Internal error: missing block before NLR branch.");
                return false;
            }
            memset(&cur_block->terminator, 0, sizeof(cur_block->terminator));
            cur_block->terminator.kind = MIR_TERM_BRANCH;
            cur_block->terminator.as.branch_term.condition.kind = MIR_VALUE_TEMP;
            cur_block->terminator.as.branch_term.condition.type = ext_type;
            cur_block->terminator.as.branch_term.condition.as.temp_index = check_temp;
            cur_block->terminator.as.branch_term.true_block = nlr_block_idx;
            cur_block->terminator.as.branch_term.false_block = continue_block_idx;

            /* Build NLR block: get value and return */
            context->current_block_index = nlr_block_idx;
            {
                CheckedType outer_ret = context->unit->return_type;
                MirBasicBlock *nlr_block;

                if (context->is_nlr_block) {
                    /* Inside an NLR block: get the value from the inner slot and
                       propagate it to this unit's outer NLR slot (capture[0]).
                       This handles `return expr` used inside a |var lambda body,
                       e.g. forPairs(a, b, (x, y) -> { if(x != y, return false); }). */
                    MirInstruction get_val_call;
                    MirValue get_val_temp;
                    MirValue outer_slot_val;

                    memset(&get_val_call, 0, sizeof(get_val_call));
                    get_val_call.kind = MIR_INSTR_CALL;
                    if (!mr_value_from_global(context->build, "__calynda_rt_nlr_get_value",
                                              ext_type, &get_val_call.as.call.callee)) {
                        free(nlr_retval_locals);
                        return false;
                    }
                    get_val_call.as.call.has_result = true;
                    get_val_call.as.call.dest_temp = context->unit->next_temp_index++;
                    get_val_call.as.call.argument_count = 1;
                    get_val_call.as.call.arguments = calloc(1,
                                                             sizeof(*get_val_call.as.call.arguments));
                    if (!get_val_call.as.call.arguments) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        mr_set_error(context->build, expression->source_span, NULL,
                                     "Out of memory while lowering NLR propagation get_value.");
                        return false;
                    }
                    if (!mr_value_clone(context->build, &nlr_slot_value,
                                        &get_val_call.as.call.arguments[0])) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        return false;
                    }
                    nlr_block = mr_current_block(context);
                    if (!nlr_block || !mr_append_instruction(nlr_block, get_val_call)) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        mr_set_error(context->build, expression->source_span, NULL,
                                     "Out of memory while lowering NLR propagation get_value.");
                        return false;
                    }

                    memset(&get_val_temp, 0, sizeof(get_val_temp));
                    get_val_temp.kind = MIR_VALUE_TEMP;
                    get_val_temp.type = ext_type;
                    get_val_temp.as.temp_index = get_val_call.as.call.dest_temp;

                    /* capture[0] is always the outer NLR slot for NLR block units */
                    memset(&outer_slot_val, 0, sizeof(outer_slot_val));
                    outer_slot_val.kind = MIR_VALUE_LOCAL;
                    outer_slot_val.type = ext_type;
                    outer_slot_val.as.local_index = 0;

                    if (!mr_emit_nlr_invoke_call(context, outer_slot_val, get_val_temp,
                                                  expression->source_span)) {
                        free(nlr_retval_locals);
                        return false;
                    }

                    nlr_block = mr_current_block(context);
                    memset(&nlr_block->terminator, 0, sizeof(nlr_block->terminator));
                    nlr_block->terminator.kind = MIR_TERM_RETURN;
                    nlr_block->terminator.as.return_term.has_value = false;
                } else if (outer_ret.kind != CHECKED_TYPE_VOID) {
                    MirInstruction get_val_call;
                    memset(&get_val_call, 0, sizeof(get_val_call));
                    get_val_call.kind = MIR_INSTR_CALL;
                    if (!mr_value_from_global(context->build, "__calynda_rt_nlr_get_value",
                                              ext_type, &get_val_call.as.call.callee)) {
                        free(nlr_retval_locals);
                        return false;
                    }
                    get_val_call.as.call.has_result = true;
                    get_val_call.as.call.dest_temp = context->unit->next_temp_index++;
                    get_val_call.as.call.argument_count = 1;
                    get_val_call.as.call.arguments = calloc(1,
                                                             sizeof(*get_val_call.as.call.arguments));
                    if (!get_val_call.as.call.arguments) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        mr_set_error(context->build, expression->source_span, NULL,
                                     "Out of memory while lowering NLR get_value call.");
                        return false;
                    }
                    if (!mr_value_clone(context->build, &nlr_slot_value,
                                        &get_val_call.as.call.arguments[0])) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        return false;
                    }
                    nlr_block = mr_current_block(context);
                    if (!nlr_block || !mr_append_instruction(nlr_block, get_val_call)) {
                        mr_instruction_free(&get_val_call);
                        free(nlr_retval_locals);
                        mr_set_error(context->build, expression->source_span, NULL,
                                     "Out of memory while lowering NLR get_value.");
                        return false;
                    }
                    nlr_block = mr_current_block(context);
                    memset(&nlr_block->terminator, 0, sizeof(nlr_block->terminator));
                    nlr_block->terminator.kind = MIR_TERM_RETURN;
                    nlr_block->terminator.as.return_term.has_value = true;
                    nlr_block->terminator.as.return_term.value.kind = MIR_VALUE_TEMP;
                    nlr_block->terminator.as.return_term.value.type = outer_ret;
                    nlr_block->terminator.as.return_term.value.as.temp_index =
                        get_val_call.as.call.dest_temp;
                } else {
                    nlr_block = mr_current_block(context);
                    memset(&nlr_block->terminator, 0, sizeof(nlr_block->terminator));
                    nlr_block->terminator.kind = MIR_TERM_RETURN;
                    nlr_block->terminator.as.return_term.has_value = false;
                }
            }

            /* Switch to continue block for normal flow */
            context->current_block_index = continue_block_idx;
            free(nlr_retval_locals);
        } else {
            free(nlr_retval_locals);
        }

        if (instruction.as.call.has_result) {
            value->kind = MIR_VALUE_TEMP;
            value->type = expression->type;
            value->as.temp_index = instruction.as.call.dest_temp;
        } else {
            value->kind = MIR_VALUE_INVALID;
            value->type = expression->type;
        }
        return true;
    }
}
