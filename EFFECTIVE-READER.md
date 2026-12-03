# Effective input reader contract

The synchronous reader in `<ckit/effective_reader.hpp>` observes one current
derived effective input. It makes no contiguous-storage promise and grants no
extra lifetime to its owner, projection or spelling support. The reader itself
expires when its visitor returns. Returned spelling views retain the existing
graph-owned backing and currentness contract.

`graph::visit_effective` is a joined observation. It refuses entry while graph
work or any graph callback is active, including another reader visitor. A
recursive graph-reader call from its visitor therefore returns a non-`ok`
result without invoking the inner visitor, even when the requested action is
read-only. Ordinary checked getters, such as `fact` and `effective_text`, remain
usable inside the visitor; callback-based inspection keeps its own entry
restrictions. Mutation, prepare, commit and run remain refused. Leaving the
visitor restores the joined callback boundary. Invalid, stale or legacy input and a null visitor
also cannot invoke a visitor; this contract does not prescribe their exact
non-`ok` result enumerators.

`context::visit_effective` belongs to an existing producer callback. It captures
the same effective presence/version and closure support as `context::effective`,
including missing observations and read overflow. Unavailable derived input or
overflow returns false without invoking the visitor; the caller still chooses
how to handle unavailable support, and overflow cannot publish staged results.
A null visitor or a legacy raw owner invalidates the delta. A raw owner remains
legacy when it has no projection: that case is not a valid derived-absence
control. Blocking a misused delta does not make it committable.

The context reader inherits its worker callback boundary; it does not acquire
the joined graph-reader boundary or toggle shared callback state. Calling the
joined graph-reader API from a producer callback is refused. Captured source
or closure changes between prepare and commit retain the existing stale-work
rejection. No persistent reader, unchecked range or independent publication
authority is created by either visitor API.
