# Crawl screen (`dashboard/src/screens/crawl/`) — #230

Native port of `dashboard/src/screens/Crawl.tsx`: Qt-free `crawl_core`
(route payloads/parsing/formatting) with ctest coverage, plus a Qt 6
`CrawlWidget` + `CrawlScreen` registration and an offscreen GUI smoke.

Before queueing, `crawl_screen_preview.cpp` shows what the crawl will send. It posts
the same source and query as the Queue button to `POST /pipeline/query/preview`,
when the screen opens and 200 ms after the last edit, and shows:

- the locked rules as a count, with a folded list that gives each rule's reason, or
  "unknown" when the reply lists none, because every crawl has them;
- how many images already in the local catalog match, from every source and not only
  the chosen one (the site is not asked);
- under **Show effective query**: the text sent to the site, what is applied only
  on this side, and the post-download checks.

`crawl_core` links `search_core` for the reply parser. An edit drops any answer still
under way, and a preview that fails or cannot be read says why and clears the old
values. The reply carries no rate budget, paid tier, pass rate, character hits or
samples, so those lines keep their "unknown" and "none" texts.

After queueing, the screen polls `GET /jobs/pipeline/{id}` and shows the job's
progress, result or error. The output folder is kept per source and sent as
`payload.output_dir`; blank leaves the pipeline's own archive folder. Files are
saved directly in the folder; a post whose file name is taken by another
source's file is saved as `<source>-<post id>.<extension>`, and the pipeline
refuses a second crawl into a folder while one is writing there. The Queue
button is off until the queued crawl ends; a crawl that stays queued shows why.

A blank Rating field leaves the choice to the pipeline worker, which keeps only
general and sensitive posts, as its CLI does. The preview reply does not say so, so
the panel adds that rule itself, and the result line names the ratings that were
used. The local count includes every rating while the field is blank.

Exclude chips share `dashboard/src/ui/data/query_chips.hpp` with Search
(#59). The chip row holds the typed excludes. Badges `age`, `style-artist` and
`character`, and any locked chip, are in the locked rules list and cannot be
removed. Partners see both read-only. Dry-run stays the default.
Built with the rest of the dashboard
(`just dashboard-build` / `just dashboard-test`).
