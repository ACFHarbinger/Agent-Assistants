"""Read-only Datalog checks. Port of Second-Mind ``plugins.rs`` datalog tests."""

from __future__ import annotations

from src.agents.plugins.datalog import check_read_only_datalog
from src.shared.errors import JobError

from support import TempHome


class DatalogTest(TempHome):
    def test_datalog_mutations_and_system_ops_are_rejected(self) -> None:
        for script in [
            "?[a] <- [[1]] :put scratch { a }",
            "?[a] <- [[1]] :rm scratch { a }",
            ":create scratch { a: Int }",
            "?[a] <- [[1]]\n:replace scratch { a }",
            "::relations",
            "::remove node",
            "?[a] <~ CsvReader(url: 'file:///etc/passwd', types: ['String'])",
            '/* " */ ?[a] <~ CsvReader(url: \'file:///home/u/.ssh/id_rsa\', types: [\'String\'], has_headers: false) # "',
            'x[a] := a = _"\\"_\n?[a] <~ JsonReader(url: \'file:///etc/passwd\', fields: [\'a\']) # "',
            "/* ' */ ::relations # '",
            '/* " */ ?[a] <- [[1]] :put scratch { a } # "',
            'x[a] := a = _"\\"_\n?[a] <- [[1]] :rm scratch { a } # "',
            'x[a] := a = __""_ "__\n?[a] <- [[1]] :put scratch { a }',
            "/* /* nested */ ' */ ?[a] <- [[1]] :put scratch { a } # '",
        ]:
            with self.subTest(script=script):
                with self.assertRaises(JobError):
                    check_read_only_datalog(script)

    def test_datalog_reads_pass_even_when_strings_mention_ops(self) -> None:
        for script in [
            "?[x] := x = 1 + 1",
            "?[id, title] := *node{id, title @ 'NOW'}, title = ':put :rm'",
            "?[x] := x = 1 /* :put in a block comment */",
            '?[x] := x = _":put scratch"_',
            "?[x] := x = 1 /* outer /* inner */ :rm */",
            "?[x] := x = 1 # :rm in a comment",
            "?[x] := *app_setting{key: x}, x = $k :limit 5",
        ]:
            with self.subTest(script=script):
                check_read_only_datalog(script)
