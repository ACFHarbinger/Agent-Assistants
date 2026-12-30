# Report card screen (`dashboard/src/screens/report_card/`) — #553

Advisory training report card and a small blind checkpoint tournament.
The card answers three questions (did it learn, is it overfitting, what to
try next), each with its threshold, source and clickable evidence. Missing
validation loss is shown as `no validation loss logged`. The tournament
reuses the Bradley-Terry fit in `control/src/dashboard/review/blind/bt.py`.
Neither view picks a winner; the overseer does.
