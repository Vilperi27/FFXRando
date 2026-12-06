#pragma once

// Chr lists handed to magic effects leave out chrs without a model, which an effect would read
// through; a fiend on the party's side gets lists its abilities never saw.
void installEffectChrs();
