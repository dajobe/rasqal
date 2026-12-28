/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 190.c - Regression tests for issue #190
 *
 * Copyright (C) 2026, David Beckett http://www.dajobe.org/
 *
 * This package is Free Software and part of Redland http://librdf.org/
 *
 * It is licensed under the following three licenses as alternatives:
 *   1. GNU Lesser General Public License (LGPL) V2.1 or any newer version
 *   2. GNU General Public License (GPL) V2 or any newer version
 *   3. Apache License, V2.0 or any newer version
 *
 * You may not use this file except in compliance with at least one of
 * the above three licenses.
 *
 * See LICENSE.html or LICENSE.txt at the top of this package for the
 * complete terms and further detail along with the license texts for
 * the licenses in COPYING.LIB, COPYING and LICENSE-2.0.txt respectively.
 *
 */

#include "rasqal_regression_test.h"

#define QUERY(string) SELECT_QUERY("?x", "{ VALUES ?x { " string " } }")

/* These run at warning level 0, so only an error can reject a query. */
#define REJECTED(name, string, message) \
  { "Rejected: " name, INVALID_QUERY, NULL, QUERY(string), message }

#define REJECTED_LONG(name, body, message) \
  REJECTED(name " in \"\"\"", "\"\"\"" body "\"\"\"", message), \
  REJECTED(name " in '''", "'''" body "'''", message)

#define REJECTED_ALL(name, body, message) \
  REJECTED(name " in \"", "\"" body "\"", message), \
  REJECTED(name " in '", "'" body "'", message), \
  REJECTED_LONG(name, body, message)

#define UNKNOWN(c) \
  REJECTED_ALL("\\" c, "a\\" c "b", "Unknown SPARQL string escape \\" c)

/* An error in a long string that starts on line 1 */
#define REJECTED_AT(name, line, body, message) \
  { "Rejected: " name " in \"\"\"", INVALID_QUERY, NULL, \
    QUERY("\"\"\"" body "\"\"\""), message, NULL, line }, \
  { "Rejected: " name " in '''", INVALID_QUERY, NULL, \
    QUERY("'''" body "'''"), message, NULL, line }

/* A query that ends inside a long string */
#define UNTERMINATED(name, line, body, message) \
  { "Unterminated: " name " in \"\"\"", INVALID_QUERY, NULL, \
    "SELECT * WHERE { ?s ?p \"\"\"" body, message, NULL, line }, \
  { "Unterminated: " name " in '''", INVALID_QUERY, NULL, \
    "SELECT * WHERE { ?s ?p '''" body, message, NULL, line }

#define END_OF_FILE "End of file in middle of long string literal"
#define UNKNOWN_BYTE "Unknown SPARQL string escape: \\ before byte "

/* The string value is given in its TSV form */
#define ACCEPTED(name, body, tsv) \
  EXPLICIT("Accepted: " name " in \"", "?x", \
           "{ VALUES ?x { \"" body "\" } }", "?x\n\"" tsv "\"\n"), \
  EXPLICIT("Accepted: " name " in '", "?x", \
           "{ VALUES ?x { '" body "' } }", "?x\n\"" tsv "\"\n"), \
  EXPLICIT("Accepted: " name " in \"\"\"", "?x", \
           "{ VALUES ?x { \"\"\"" body "\"\"\" } }", "?x\n\"" tsv "\"\n"), \
  EXPLICIT("Accepted: " name " in '''", "?x", \
           "{ VALUES ?x { '''" body "''' } }", "?x\n\"" tsv "\"\n")

const regression_test tests_190[] = {
  UNKNOWN("q"),
  /* Escapes from C and from regular expressions */
  UNKNOWN("a"), UNKNOWN("v"), UNKNOWN("0"), UNKNOWN("x"), UNKNOWN("d"),
  UNKNOWN("s"), UNKNOWN("w"), UNKNOWN("$"), UNKNOWN("("), UNKNOWN("["),
  /* Escapes only allowed in prefixed names */
  UNKNOWN("."), UNKNOWN("-"), UNKNOWN("~"), UNKNOWN("_"), UNKNOWN("%"),
  UNKNOWN("/"),
  /* Escapes are case sensitive */
  UNKNOWN("N"), UNKNOWN("T"), UNKNOWN("B"), UNKNOWN("R"), UNKNOWN("F"),

  REJECTED_ALL("escape after an escaped backslash", "a\\\\\\qb",
               "Unknown SPARQL string escape \\q"),
  REJECTED_ALL("escape at the start", "\\qb",
               "Unknown SPARQL string escape \\q"),
  REJECTED_ALL("escape at the end", "b\\q",
               "Unknown SPARQL string escape \\q"),
  REJECTED_ALL("escape after valid escapes", "\\n\\u00E9\\q",
               "Unknown SPARQL string escape \\q"),
  REJECTED_ALL("two unknown escapes give one error", "\\q\\z",
               "Unknown SPARQL string escape \\q"),
  REJECTED_ALL("space", "a\\ b", UNKNOWN_BYTE "0x20"),
  REJECTED_ALL("tab", "a\\\tb", UNKNOWN_BYTE "0x09"),
  REJECTED_ALL("non-ASCII", "a\\\xc3\xa9" "b", UNKNOWN_BYTE "0xC3"),
  REJECTED_LONG("newline", "a\\\nb", UNKNOWN_BYTE "0x0A"),
  REJECTED_LONG("carriage return", "a\\\r\nb", UNKNOWN_BYTE "0x0D"),
  /* The lexer decodes a long string in parts, split at quotes */
  REJECTED("escape after a quote in \"\"\"", "\"\"\"a\"b\\q\"\"\"",
           "Unknown SPARQL string escape \\q"),
  REJECTED("escape after a quote in '''", "'''a'b\\q'''",
           "Unknown SPARQL string escape \\q"),
  REJECTED("newline after a quote in \"\"\"", "\"\"\"a\"b\\\n\"\"\"",
           UNKNOWN_BYTE "0x0A"),
  REJECTED("newline after a quote in '''", "'''a'b\\\n'''",
           UNKNOWN_BYTE "0x0A"),

  REJECTED_AT("line of an escape before newlines", 1, "a\\qb\n\n",
              "Unknown SPARQL string escape \\q"),
  REJECTED_AT("line of an escape between newlines", 3, "a\n\nb\\qc\n\n",
              "Unknown SPARQL string escape \\q"),
  REJECTED_AT("line of a bad Unicode escape", 2, "a\nb\\u00G9\n\n",
              "Bad \\u escape"),
  REJECTED_AT("line of an escaped space", 2, "a\nb\\ \n\n",
              UNKNOWN_BYTE "0x20"),
  REJECTED_AT("line of an escaped newline", 2, "a\nb\\\n\n",
              UNKNOWN_BYTE "0x0A"),
  REJECTED_AT("line after \\n escapes", 2, "\\n\\n\n\\q",
              "Unknown SPARQL string escape \\q"),
  { "Rejected: line of an error after a long string", INVALID_QUERY, NULL,
    QUERY("\"\"\"a\n\"b\n\"\"\" '''a\n'b\n''' \n\"\\q\""),
    "Unknown SPARQL string escape \\q", NULL, 6 },

  UNTERMINATED("no backslash", 2, "a\nb", END_OF_FILE),
  UNTERMINATED("backslash", 2, "a\nb\\", END_OF_FILE),
  UNTERMINATED("only a backslash", 1, "\\", END_OF_FILE),
  UNTERMINATED("escaped backslash", 1, "a\\\\", END_OF_FILE),
  /* A space in the query itself is an unknown escape */
  UNTERMINATED("backslash and space", 1, "a\\ ", UNKNOWN_BYTE "0x20"),
  UNTERMINATED("backslash and newline", 1, "a\\\n", UNKNOWN_BYTE "0x0A"),
  UNTERMINATED("unknown escape", 1, "a\\q", "Unknown SPARQL string escape \\q"),

  REJECTED_ALL("short \\u", "a\\u12", "SPARQL string \\u over end of line"),
  REJECTED_ALL("short \\U", "a\\U0000004",
               "SPARQL string \\U over end of line"),
  REJECTED_ALL("bad \\u digit", "a\\u00G9b", "Bad \\u escape"),
  REJECTED_ALL("bad \\U digit", "a\\U0000004Gb", "Bad \\U escape"),
  REJECTED_ALL("code point too large", "\\U00110000",
               "Bad SPARQL string Unicode character"),

  /* Other places that take a string */
  { "Rejected: triple pattern", INVALID_QUERY, NULL,
    "SELECT * WHERE { ?s ?p \"a\\qb\"@en }",
    "Unknown SPARQL string escape \\q" },
  { "Rejected: regular expression", INVALID_QUERY, NULL,
    "SELECT * WHERE { ?s ?p ?o FILTER(REGEX(?o, \"a\\.b\")) }",
    "Unknown SPARQL string escape \\." },
  { "Rejected: SEPARATOR", INVALID_QUERY, NULL,
    "SELECT (GROUP_CONCAT(?o; SEPARATOR=\"\\|\") AS ?x) WHERE { ?s ?p ?o }",
    "Unknown SPARQL string escape \\|" },
  { "Rejected: INSERT DATA", INVALID_QUERY, NULL,
    "INSERT DATA { <s> <p> '''a\\qb''' }",
    "Unknown SPARQL string escape \\q" },

  /* String escapes stay invalid in names */
  { "Rejected: variable name", INVALID_QUERY, NULL,
    "SELECT * WHERE { ?s ?p ?a\\qb }", "Illegal string escape \\q" },
  { "Rejected: prefixed name", INVALID_QUERY, NULL,
    SELECT_QUERY("*", "{ ?s ?p :a\\qb }"), "Illegal string escape \\q" },

  ACCEPTED("no escapes", "aqb", "aqb"),
  ACCEPTED("empty", "", ""),
  ACCEPTED("\\t \\n \\r", "a\\tb\\nc\\rd", "a\\tb\\nc\\rd"),
  ACCEPTED("\\b and \\f", "a\\bc\\fd", "a\\u0008c\\u000Cd"),
  /* Both quotes can be escaped whichever is the delimiter */
  ACCEPTED("\\\"", "a\\\"b", "a\\\"b"),
  ACCEPTED("\\'", "a\\'b", "a'b"),
  ACCEPTED("\\\\", "a\\\\b", "a\\\\b"),
  ACCEPTED("escaped backslash before q", "a\\\\qb", "a\\\\qb"),
  ACCEPTED("two escaped backslashes before q", "a\\\\\\\\qb",
           "a\\\\\\\\qb"),
  ACCEPTED("escaped backslash before u", "a\\\\u0041", "a\\\\u0041"),
  ACCEPTED("escaped backslash at the end", "a\\\\", "a\\\\"),
  ACCEPTED("Unicode escapes", "\\u0041\\u00e9\\U0001F600z",
           "A\\u00E9\\U0001F600z"),
  /* The decoded backslash does not start another escape */
  ACCEPTED("Unicode escape for a backslash before q", "\\u005Cq", "\\\\q"),
  ACCEPTED("literal non-ASCII", "\xc3\xa9", "\\u00E9"),
  EXPLICIT("Accepted: regular expression escape", "?x",
           "{ VALUES ?x { \"a.b\" \"acb\" } FILTER(REGEX(?x, \"a\\\\.b\")) }",
           "?x\n\"a.b\"\n"),
  /* A backslash outside a string is not affected */
  EXPLICIT("Accepted: unknown escape in a comment", "?x",
           "{ VALUES ?x { \"a\" } # \"\\q\"\n }", "?x\n\"a\"\n"),
  TEST_END
};
