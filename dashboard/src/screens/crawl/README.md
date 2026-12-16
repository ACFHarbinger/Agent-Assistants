# Crawl screen (`dashboard/src/screens/crawl/`) — #230

Native port of `dashboard/src/screens/Crawl.tsx`: Qt-free `crawl_core`
(route payloads/parsing/formatting) with ctest coverage, plus a Qt 6
`CrawlWidget` + `CrawlScreen` registration and an offscreen GUI smoke.

After queueing, the screen polls `GET /jobs/pipeline/{id}` and shows the job's
progress, result or error. The output folder is kept per source and sent as
`payload.output_dir`; blank leaves the pipeline's own archive folder. Files are
saved directly in the folder; a post whose file name is taken by another
source's file is saved as `<source>-<post id>.<extension>`, and the pipeline
refuses a second crawl into a folder while one is writing there. The Queue
button is off until the queued crawl ends; a crawl that stays queued shows why.

A blank Rating field leaves the choice to the pipeline worker, which keeps only
general and sensitive posts, as its CLI does; the result line names the ratings
that were used.

Exclude chips share `dashboard/src/ui/data/query_chips.hpp` with Search
(#59). Badges `age`, `style-artist` and `character`, and any locked chip,
cannot be removed. Partners see the row read-only. Dry-run stays the default.
Built with the rest of the dashboard
(`just dashboard-build` / `just dashboard-test`).
