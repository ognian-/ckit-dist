#pragma once

#include <ckit/core.hpp>

namespace ckit::grammar {

inline constexpr size_t max_alternatives = 16, max_atoms = 64,
                        max_captures = 8, max_steps = 256,
                        max_inputs = 8, max_predicates = 8;
// Binary operators are probed directly; their table does not occupy the
// syntax_matches array used by operand alternatives.
inline constexpr size_t max_binary_operators = 32;
inline constexpr uint8_t no_capture = 255, no_input = 255;
inline constexpr uint16_t no_native = 65535;

enum class status : uint8_t {
  matched, no_match, need_input, blocked, invalid, exhausted, native_error
};

struct token_view { ckit::token_kind kind{}; text_view text{}; };
struct group_extent {
  size_t begin{},end{};
  grammarlet_kind kind{grammarlet_kind::region};
};
// Callbacks borrow their input only for this invocation. Token indices, not
// token/source pointers, are retained in matches. The callback is pure.
struct token_stream {
  void const* user{};
  size_t count{};
  token_view (*at)(void const*, size_t) noexcept{};
  // Pure lookup over caller-validated captured geometry. The token-count
  // argument is count, so metadata can be checked before reading a closer.
  // matched supplies a complete extent of requested delimiter kind; no_match
  // is an unrelated/different opener; need_input is a matching opener whose
  // group is open or unavailable. Contradictory metadata/foreign closers are
  // invalid. No other status is permitted; only matched publishes the extent.
  // The callback owns spelling/support/currency checks, not cursor movement.
  status (*group)(void const*,size_t opener,size_t token_count,
                  grammarlet_kind requested,group_extent&) noexcept{};
};
enum class atom_kind : uint8_t { literal, token_kind, native_terminal, remainder, family, closed_group };
struct atom {
  atom_kind kind{};
  text_view literal{};
  ckit::token_kind token{};
  uint16_t terminal{};
  uint8_t capture{no_capture};
  bool lookahead{};
};
// closed_group selects parentheses/brackets/braces through atom.terminal's
// grammarlet_kind value (region is invalid). The engine consumes and captures
// the complete nonempty [cursor,end) extent, validating requested kind, exact
// begin and the current match fence. Lookahead captures without advancing.
// One attempted group atom costs one ordinary syntax step; no budget renews.
// Any group atom in the table or its immutable families requires stream.group.
struct production {
  uint32_t id{};
  uint64_t candidates{};
  atom const* atoms{};
  size_t count{};
};
struct syntax_description {
  production const* alternatives{};
  size_t count{};
  bool whole{};
};
struct token_range { size_t begin{}, end{}; bool present{}; };
struct syntax_match {
  uint32_t id{};
  uint64_t candidates{};
  size_t consumed{};
  token_range captures[max_captures]{};
};
struct syntax_matches { syntax_match matches[max_alternatives]{}; size_t count{}; };
struct terminal_bindings {
  // Tests the token at position; it may inspect adjacent lexical information,
  // but cannot consume a custom range or mutate graph/consumer state.
  bool (*test)(void const*, uint16_t, token_stream const&, size_t) noexcept{};
  void const* user{};
  size_t count{};
  // Family atoms index this immutable local table through atom.terminal.
  // Every entry is a consuming prefix description without remainder atoms;
  // the entire table (including unused entries) must be valid and acyclic.
  syntax_description const* families{};
  size_t family_count{};
};
// Return ALL successful alternatives in authored order. consumed is an absolute
// stream index. Remainder is nonempty. NeedInput is only returned when no match
// succeeds and a viable prefix runs out of input. Invalid/exhausted leave output
// exactly unchanged; no_match/need_input write a canonical empty result.
// Families preserve every child success through the remaining outer suffix.
// Child captures are scoped; a capture on the family atom retains its complete
// range (also for lookahead). Limits remain per description for authored atoms,
// cumulative for runtime steps, and16 for completed root matches. No child
// invocation renews the step budget or imposes an intermediate match cap.
status match(syntax_description const&, token_stream const&, size_t begin,
             size_t end, syntax_matches&, terminal_bindings = {},
             size_t maximum_steps = max_steps) noexcept;

struct requirement { uint64_t key{}; bool optional_owner{}; };
struct input_binding {
  region_handle owner{};
  bool enabled{true};
  // Absent nested retains the legacy region namespace, including owner{} as
  // a graph-wide input. Both a nonempty region and nested owner are invalid.
  nested_work_handle nested{};
};
// Transient observations borrow values only through select_clause(). An enabled
// missing input is unknown support, not a completed zero/negative value.
struct input_view {
  fact_value const* value{};
  bool enabled{true};
  bool present{};
};
// Both the input and word are bounded indices; expected value must be a subset
// of mask. A zero present fact is a real negative, never missing support.
struct predicate {
  uint8_t input{}, word{};
  uint64_t mask{}, value{};
};
struct clause {
  predicate const* predicates{};
  size_t count{};
  uint16_t native_action{no_native};
  uint8_t copy_input{no_input};
  fact_value literal{};
  bool narrow{}, emit{};
  uint64_t candidates{};
};
// Nonempty tables use the existing alternative/predicate/input limits above.
// Preflight ALL clause/predicate/copy-input geometry and enabled present value
// pointers before selection. ALL enabled inputs must be present, including
// inputs unused by an earlier matching clause; otherwise return blocked.
// Disabled inputs are ignored and cannot satisfy predicates or copy_input.
// Select the FIRST satisfied clause, writing only its index on matched. Every
// other status leaves that index unchanged. Payload/action/publication fields
// are not executed: no callback, graph read, allocation, emit, narrow or delta.
// Graph apply() separately enforces optional-owner and native-binding rules.
status select_clause(clause const*, size_t clause_count,
                     input_view const*, size_t input_count,
                     size_t& selected_clause) noexcept;
struct semantic_description {
  requirement const* requirements{};
  size_t input_count{};
  clause const* clauses{};
  size_t count{};
  uint64_t output_key{};
  fact_domain output_domain{fact_domain::semantic};
};
enum class target_kind : uint8_t { none, subject, raw, effective };
struct semantic_target {
  target_kind kind{};
  uint32_t raw_index{};
  effective_grammarlet_handle effective{};
};
enum class native_result : uint8_t { ready, blocked, error };
// Native leaves can capture dynamic context.read dependencies and prepare one
// pointer-free value. They receive NO delta and cannot publish/narrow. They must
// return blocked for unknown dynamic support, not fabricate a negative value.
using native_action = native_result (*)(context&, void*, uint16_t,
    fact_value const*, size_t, fact_value&, diagnostic&) noexcept;
struct semantic_bindings {
  input_binding const* inputs{};
  size_t count{};
  semantic_target target{};
  native_action action{};
  void* user{};
  size_t native_action_count{};
};
// Preflight the WHOLE table, binding geometry and provider lifetimes before any
// read/leaf/action. A live quarantined provider is valid binding geometry: its
// declared fact read captures a wait and blocks without native effects. Invalid
// or retired provider handles refuse before reads. Require ALL enabled facts;
// select the FIRST satisfied clause; prepare its
// native value; only then perform helper-owned narrowing/emission. Disabled
// owners are permitted only for explicitly optional requirements with an empty
// owner handle (never a way to suppress a real predecessor). Block/error
// and no_match perform no helper-owned emit/narrow. The core still owns commit,
// source versions, stale rejection and the existing read/output budgets.
status apply(semantic_description const&, semantic_bindings const&,
             context&, delta&) noexcept;

enum class associativity : uint8_t { left, right };
struct binary_operator {
  uint32_t id{};
  atom const* atoms{};
  size_t count{};
  uint16_t precedence{}; // Larger values bind more tightly; zero is invalid.
  associativity association{associativity::left};
};
struct binary_syntax_description {
  binary_operator const* operators{};
  size_t count{};
};
struct binary_semantic_binding { uint32_t operator_id{}; uint16_t native_action{}; };
struct binary_semantic_description {
  binary_semantic_binding const* bindings{};
  size_t count{};
};
inline constexpr size_t max_binary_steps = 1048576, max_binary_depth = 256;
struct binary_budget {
  size_t maximum_steps{65536}, maximum_depth{max_binary_depth};
  size_t steps{}, depth{};
};
struct binary_callbacks {
  // Matched operands must advance within [cursor,end]. Values are opaque to
  // the driver (for example a counted AST ID or a checked integer).
  status (*operand)(void*, token_stream const&, size_t& cursor, size_t end,
                    uint64_t&) noexcept{};
  // Optional only for a canonical empty operator/semantic table pair.
  status (*reduce)(void*, uint16_t native_action, uint32_t operator_id,
                   token_range operation, uint64_t lhs, uint64_t rhs,
                   uint64_t&) noexcept{};
  // Optional lexical-only rejection, before matching/binding power. False
  // returns native_error; the consumer owns its diagnostic. No precedence is
  // passed to native callbacks. Pure terminals may inspect spelling adjacency.
  bool (*lexical_guard)(void*, token_stream const&, size_t first, size_t end) noexcept{};
  terminal_bindings terminals{};
  void* user{};
  size_t native_action_count{};
};
// Canonical empty tables have null pointers/count0; the operand callback still
// runs, while reduction is optional. Nonnull count0 tables are invalid.
// A nonempty table has <=32 operators/64 total atoms, unique IDs and exactly
// one semantic binding per ID. Remainders/families/groups/captures are forbidden; each spelling
// consumes >=1 token. Whole-table validation precedes native callbacks. Choose
// the longest lexical match BEFORE precedence (authored order breaks ties).
// Successful prefix parsing stops before a nonoperator; a viable incomplete
// operator spelling returns need_input. Consumers own delimiter/whole checks.
// Cursor/value stay exactly unchanged on ALL failures. Native callback effects
// (private AST appends, diagnostics, captured reads) are NOT rolled back.
// Share one budget through native parenthesis reentry: charge frame entry,
// each attempted atom, operand call and reduction call. Steps persist on error;
// active depth is restored. Lower caller limits are permitted, not expanded
// consumer syntax capacities. A callback success is status::matched.
status parse_binary(binary_syntax_description const&,
                    binary_semantic_description const&, token_stream const&,
                    size_t& cursor, size_t end, uint64_t& value,
                    binary_callbacks const&, binary_budget&) noexcept;

enum class operand_phase : uint8_t { prefix = 1, primary };
enum class operand_form : uint8_t { atom, prefix, group, composition };
struct operand_syntax_description { syntax_description prefixes{}, primaries{}; };
struct operand_binding {
  operand_phase phase{operand_phase::primary};
  uint32_t head_id{};
  operand_form form{operand_form::atom};
  uint16_t before_action{no_native}, value_action{no_native};
  syntax_description const* closing{};
  uint16_t composition_index{no_native};
};
struct operand_semantic_description {
  // input0: actual candidate union in word0, phase in word1. Optional observed
  // facts occupy input1, disabled without observe. Route native_action indexes
  // bindings; graph actions are forbidden here.
  clause const* routes{};
  size_t route_count{};
  operand_binding const* bindings{};
  size_t binding_count{};
};
enum class expression_problem : uint8_t { operand, closing, group_depth, prefix_depth, grammar, conditional_separator, conditional_arm, sequence_arm, assignment_arm,
  composition_open,composition_item,composition_separator,composition_close };
struct expression_diagnostic {
  expression_problem problem{expression_problem::grammar};
  status outcome{status::invalid};
  operand_phase phase{operand_phase::primary};
  uint32_t head_id{};
  token_range head{};
  size_t cursor{}, end{};
};
// One authored conditional tail. Both productions consume tokens, have zero
// candidates and forbid captures/lookahead/remainder; their combined atom
// count obeys max_atoms. IDs match the separate semantic binding.
struct conditional_syntax_description {
  production const* opener{};
  production const* separator{};
};
struct conditional_semantic_binding {
  uint32_t opener_id{}, separator_id{};
  uint16_t native_action{no_native};
};
struct sequence_syntax_description { production const* separator{}; };
struct sequence_semantic_binding {
  uint32_t separator_id{};
  uint16_t native_action{no_native};
};
struct assignment_syntax_description {
  production const* operators{};
  size_t count{};
};
struct composition_syntax_description;
struct composition_semantic_description;
struct postfix_syntax_description {
  production const* operation{};
  composition_syntax_description const* composed{};
};
struct postfix_semantic_binding {
  uint32_t operation_id{};
  uint16_t native_action{no_native};
  composition_semantic_description const* composed{};
};
struct composition_binding;
struct expression_callbacks {
  // matched supplies completed support, including zero; blocked is unknown.
  // Observation cannot change cursor or choose the semantic route.
  // Observe/leaf accept only matched, blocked or native_error; others are invalid.
  status (*observe)(void*, operand_phase, token_stream const&, size_t begin,
                    size_t end, syntax_matches const&, fact_value&) noexcept{};
  // Value/storage leaves, never child parsers. Absent before/child are zero.
  status (*leaf)(void*, uint16_t action, uint32_t head_id, token_range head,
                 uint64_t before, uint64_t child, uint64_t&) noexcept{};
  status (*reduce)(void*, uint16_t action, uint32_t operator_id,
                   token_range operation, uint64_t lhs, uint64_t rhs,
                   uint64_t&) noexcept{};
  bool (*operand_guard)(void*, operand_phase, token_stream const&,
                        size_t first, size_t end) noexcept{};
  bool (*lexical_guard)(void*, token_stream const&, size_t first, size_t end) noexcept{};
  void (*diagnose)(void*, expression_diagnostic const&) noexcept{};
  terminal_bindings terminals{};
  void* user{};
  size_t leaf_action_count{}, binary_action_count{};
  // Value reducer only; runtime branch selection/laziness is consumer-owned.
  status (*reduce3)(void*, uint16_t action, uint32_t opener_id,
                   token_range opener, token_range separator,
                   uint64_t test, uint64_t yes, uint64_t no, uint64_t&) noexcept{};
  size_t conditional_action_count{};
  composition_binding const* compositions{};
  size_t composition_count{};
};
// A compiled bundle of the existing expression grammars. Optional tail pairs
// are enabled together; assignment requires conditional+sequence, and postfix
// requires all three. Neither this bundle nor composition owns token storage.
struct expression_program {
  binary_syntax_description const* binary_syntax{};
  binary_semantic_description const* binary_meaning{};
  operand_syntax_description const* operands{};
  operand_semantic_description const* operand_meaning{};
  conditional_syntax_description const* conditional_syntax{};
  conditional_semantic_binding const* conditional_meaning{};
  sequence_syntax_description const* sequence_syntax{};
  sequence_semantic_binding const* sequence_meaning{};
  assignment_syntax_description const* assignment_syntax{};
  binary_semantic_description const* assignment_meaning{};
  postfix_syntax_description const* postfix_syntax{};
  postfix_semantic_binding const* postfix_meaning{};
};
enum class composition_entry : uint8_t { binary,conditional,assignment,sequence,syntax };
struct composition_item {
  composition_entry entry{composition_entry::assignment};
  syntax_description const* syntax{}; // Only syntax items use this field.
};
struct composition_repetition {
  syntax_description const* header{}; // Null names a body-only member.
  composition_entry entry{composition_entry::assignment};
  // Consumer member bound, independent of the grammar's alternative count.
  // Every member consumes tokens and the ordinary expression work budget.
  size_t minimum{1},maximum{8};
};
// A consuming optional prefix supplies one expression before the body. The
// same prefix may decorate each member of a repeated composition body.
// Its before hook receives the opening ID/range and accumulator. Its after
// hook receives the closing ID, expression body range/value and accumulator.
// Absent prefixes preserve the accumulator. Prefixes use the same work/depth
// budget; failure preserves external cursor/value, not native partial effects.
struct composition_prefix {
  syntax_description const* opening{};
  composition_entry entry{composition_entry::conditional};
  syntax_description const* closing{};
};
struct composition_syntax_description {
  syntax_description const* opening{};
  composition_item const* items{};
  size_t count{};
  syntax_description const* separator{}; // Required when count>1 or repeated.
  syntax_description const* closing{};
  composition_repetition const* repeated{};
  composition_prefix const* prefix{}; // Requires one fixed expression item.
};
struct composition_semantic_description {
  uint16_t before_action{no_native};
  uint16_t const* item_actions{};
  size_t count{};
  uint16_t after_action{no_native};
  uint16_t repeat_before_action{no_native},repeat_after_action{no_native};
  uint16_t prefix_before_action{no_native},prefix_after_action{no_native};
};
struct composition_binding {
  composition_syntax_description const* syntax{};
  composition_semantic_description const* meaning{};
};
// Heterogeneous tuple composition, optionally followed by bounded headed
// members, with consuming opener/separator/close. Fixed tuples stay unchanged.
// Expression items reenter this SAME machine at the authored level; groups and
// conditional middles retain their existing sequence grammar. Syntax items
// execute ordinary immutable productions. No native callback parses children.
// Preflight every table/action before reading tokens or invoking callbacks.
// Composition syntax components jointly retain16 alternatives/64 direct atoms;
// expression grammars retain their existing independent geometry. Components
// forbid whole and direct remainder/lookahead but may capture; referenced
// families keep their existing validity rules. First authored match wins.
// Item actions use leaf(action,syntaxID,range,accumulator,child,out): expression
// syntaxID=0 and child is its completed value; syntax child=0. No action copies
// an expression child or retains the accumulator for syntax. Optional before/
// after leaves receive opening/closing matches, child=0. Before starts at0.
// One depth frame spans the tuple and is restored on every return; expression
// work/depth remain cumulative without per-item resets. Native partial effects
// are not rolled back; external cursor/value change only on matched. Diagnostic
// composition head_id is the item index (count for final completion).
status parse_composition(expression_program const&,composition_syntax_description const&,
    composition_semantic_description const&,token_stream const&,size_t& cursor,
    size_t end,uint64_t& value,expression_callbacks const&,binary_budget&,
    size_t maximum_group_depth=max_binary_depth,size_t maximum_operand_depth=0) noexcept;
// Local operand compositions may recur through expression children. Every
// table is preflighted, openings consume, and the same work/depth limits bound
// nesting. A body-only repeated tail has0..16 members within its authored bounds;
// headed repetitions retain a positive minimum, as before.
// It follows the fixed prefix, with one separator before each member. Its
// before leaf receives header ID/range and accumulator; its after leaf receives
// that ID, the completed body range/value and header accumulator. Neither leaf
// parses. A null header supplies ID0 and a present empty range at the body start
// to the before hook; the after hook receives ID0 and the completed body range.
// Every body must consume tokens, including with minimum0/null header. Missing
// hooks retain the accumulator. Old headed repeats and fixed tuples are unchanged.
// This program entry enables local operand compositions; earlier overloads
// retain their original fixed operand forms and reject composition bindings.
status parse_expression(expression_program const&,token_stream const&,size_t& cursor,
    size_t end,uint64_t& value,expression_callbacks const&,binary_budget&,
    size_t maximum_group_depth=max_binary_depth,size_t maximum_operand_depth=0) noexcept;
// Fixed forms: atom; prefix head -> optional prelude -> operand child -> wrap;
// group head -> binary child -> required close -> optional wrap. Prefix absence
// alone attempts primary. Validate ALL geometry before callbacks. Heads and
// closers consume tokens, forbid remainder and share existing16/64/8 limits.
// Selected bindings must name an actual matched head in their phase. Matching
// scratch retires before recursion. SAME binary budget survives reentry; depth
// counts binary frames only. Active prefixes use maximum_depth, groups use
// maximum_group_depth (zero forbids groups), without doubling binary depth.
// Optional maximum_operand_depth bounds active prefixes+groups together; zero
// DISABLES this additional bound. A nonzero limit is at most256 and is checked
// before a selected prefix/group's prelude or child. Atoms do not add depth.
// Engine operations charge steps; head/close matches retain match()'s work cap.
// Failure preserves cursor/value, not native partial effects or charged steps.
status parse_expression(binary_syntax_description const&,
    binary_semantic_description const&, operand_syntax_description const&,
    operand_semantic_description const&, token_stream const&, size_t& cursor,
    size_t end, uint64_t& value, expression_callbacks const&, binary_budget&,
    size_t maximum_group_depth = max_binary_depth,
    size_t maximum_operand_depth = 0) noexcept;

// Opt-in conditional level below the entire binary table, right associative.
// Top and group reentry use the SAME engine/budget; prefix children remain
// operands. Matched tails hold one budget-depth frame while parsing both arms.
// All tables/bindings are checked before callbacks. Failures preserve external
// cursor/value, not native partial values or charged work. Missing arms or a
// separator at EOF report need_input. The original overload stays disabled.
status parse_expression(binary_syntax_description const&,
    binary_semantic_description const&, operand_syntax_description const&,
    operand_semantic_description const&, conditional_syntax_description const&,
    conditional_semantic_binding const&, token_stream const&, size_t& cursor,
    size_t end, uint64_t& value, expression_callbacks const&, binary_budget&,
    size_t maximum_group_depth = max_binary_depth,
    size_t maximum_operand_depth = 0) noexcept;

// Opt-in left-associated sequence below conditional. TOP/GROUP and the
// conditional middle use sequence; the conditional false arm remains
// conditional. The authored consuming separator has no candidates, captures,
// lookahead or remainder. It uses reduce/binary_action_count, not a parser
// callback. Conditional+sequence tail atoms share max_atoms. All other
// budgets, staged cursor/value guarantees and old overloads stay unchanged.
status parse_expression(binary_syntax_description const&,
    binary_semantic_description const&, operand_syntax_description const&,
    operand_semantic_description const&, conditional_syntax_description const&,
    conditional_semantic_binding const&, sequence_syntax_description const&,
    sequence_semantic_binding const&, token_stream const&, size_t& cursor,
    size_t end, uint64_t& value, expression_callbacks const&, binary_budget&,
    size_t maximum_group_depth = max_binary_depth,
    size_t maximum_operand_depth = 0) noexcept;

// Opt-in right-associated assignment between conditional and sequence. Its
// nonempty operator table has unique IDs and exactly one binding per ID in the
// separate binary semantic description; reduce/binary_action_count supply the
// value leaf. Operators consume tokens and forbid candidates, captures,
// lookahead and remainder. Conditional+sequence+assignment tails jointly obey
// max_alternatives/max_atoms. Longest assignment spelling wins, authored order
// breaks equal-length ties. Binary heads must stop before tail spellings;
// authors with split compound tokens use pure terminals to exclude prefixes.
// TOP/GROUP and the conditional middle admit assignment through sequence;
// the conditional false arm remains conditional. A matched assignment holds
// one existing budget-depth frame through its RHS; all preflight, staged
// cursor/value guarantees and disabled overload behavior remain unchanged.
status parse_expression(binary_syntax_description const&,
    binary_semantic_description const&, operand_syntax_description const&,
    operand_semantic_description const&, conditional_syntax_description const&,
    conditional_semantic_binding const&, sequence_syntax_description const&,
    sequence_semantic_binding const&, assignment_syntax_description const&,
    binary_semantic_description const&, token_stream const&, size_t& cursor,
    size_t end, uint64_t& value, expression_callbacks const&, binary_budget&,
    size_t maximum_group_depth = max_binary_depth,
    size_t maximum_operand_depth = 0) noexcept;

// Opt-in iterative postfix tail after a completed atom/group, before any
// enclosing prefix value leaf. Prefix forms do not receive an outer postfix
// scan; their operand children do. The consuming production forbids candidates,
// captures, lookahead and remainder; it shares the existing16/64 tail geometry
// with conditional/sequence/assignment. Its leaf receives the operator range,
// before=0 and child=current value, using leaf_action_count and the SAME work
// budget. Iteration adds no recursion depth. Preflight and cursor/value staging
// remain unchanged. Only complete postfix spellings consume; an incomplete
// probe falls through to the lower expression phases. All earlier overloads
// keep postfix disabled.
// An optional paired composed descriptor adds a postfix with expression/syntax
// children. Its consuming opener is probed after the ordinary operation; once
// matched, the SAME composition machine parses its children/close. The saved
// lhs seeds its accumulator: before/item/after leaves receive that evolving
// value as before, and each expression item receives its parsed child normally.
// Neither callbacks nor a consumer reparse children. Payloads share expression
// work/depth limits; nested compositions consume group/operand depth. The child
// descriptor retains its own16/64 geometry and its opener also occupies outer
// postfix-tail geometry. Old aggregate defaults keep composition disabled; an
// operation may be null when only a composed postfix is authored. External
// cursor/value remain staged on failure; native effects and work stay charged.
status parse_expression(binary_syntax_description const&,
    binary_semantic_description const&, operand_syntax_description const&,
    operand_semantic_description const&, conditional_syntax_description const&,
    conditional_semantic_binding const&, sequence_syntax_description const&,
    sequence_semantic_binding const&, assignment_syntax_description const&,
    binary_semantic_description const&, postfix_syntax_description const&,
    postfix_semantic_binding const&, token_stream const&, size_t& cursor,
    size_t end, uint64_t& value, expression_callbacks const&, binary_budget&,
    size_t maximum_group_depth = max_binary_depth,
    size_t maximum_operand_depth = 0) noexcept;

char const* status_name(status) noexcept;

} // namespace ckit::grammar
