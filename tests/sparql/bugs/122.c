/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 122.c - Regression tests for issue #122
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

#define NOT_ALLOWED "IRI reference contains a character that is not allowed: "

#define REJECTED(name, query, message) \
  { name, INVALID_QUERY, NULL, query, message }

#define BAD_ESCAPE4 "Bad \\u escape: expected 4 hexadecimal digits"
#define BAD_ESCAPE8 "Bad \\U escape: expected 8 hexadecimal digits"
#define MALFORMED(escape, message) \
  REJECTED("Malformed IRI escape " escape, \
           "SELECT * WHERE { ?s ?p <urn:a" escape "b> }", message)

/* An excluded character given by its 4 hex digits */
#define ESCAPED(hex) \
  REJECTED("Escaped U+" hex, \
           "SELECT * WHERE { ?s ?p <http://example.org/a\\u" hex "b> }", \
           NOT_ALLOWED "U+" hex)

/* The error for a literal character also explains the less-than operator,
 * since the lexer cannot tell which was meant */
#define LITERAL(hex) \
  NOT_ALLOWED "U+" hex \
  " (a less-than operator before a letter needs a space after it)"

/* An excluded character written literally */
#define RAW(hex, c) \
  REJECTED("Literal U+" hex, \
           "SELECT * WHERE { ?s ?p <http://example.org/a" c "b> }", \
           LITERAL(hex))

/* Each place an IRI reference can appear, using the same bad one */
#define BAD "<http://example.org/a\\u0020b>"
#define POSITION(name, query) \
  REJECTED("Position: " name, query, NOT_ALLOWED "U+0020")

#define PREFIXED(name, local, message) \
  REJECTED("Prefixed name: " name, \
           SELECT_QUERY("*", "{ ?s ?p :a" local "b }"), message)

/* An IRI term and its exact TSV form, which escapes non-ASCII */
#define ACCEPTED(name, iri, tsv) \
  { "Accepted: " name, INLINE_QUERY, "38-data.ttl", \
    "BASE <http://example.org/dir/file> " \
    "SELECT ?x WHERE { VALUES ?x { " iri " } }", "?x\n" tsv "\n" }

#define COMPARED(expr) \
  EXPLICIT("Operator: " expr, "?a", \
           "{ VALUES (?a ?b ?c ?d) { (1 2 4 3) (2 1 4 3) } FILTER(" expr ") }", \
           "?a\n1\n")

const regression_test tests_122[] = {
  ESCAPED("0000"), ESCAPED("0001"), ESCAPED("0002"), ESCAPED("0003"),
  ESCAPED("0004"), ESCAPED("0005"), ESCAPED("0006"), ESCAPED("0007"),
  ESCAPED("0008"), ESCAPED("0009"), ESCAPED("000A"), ESCAPED("000B"),
  ESCAPED("000C"), ESCAPED("000D"), ESCAPED("000E"), ESCAPED("000F"),
  ESCAPED("0010"), ESCAPED("0011"), ESCAPED("0012"), ESCAPED("0013"),
  ESCAPED("0014"), ESCAPED("0015"), ESCAPED("0016"), ESCAPED("0017"),
  ESCAPED("0018"), ESCAPED("0019"), ESCAPED("001A"), ESCAPED("001B"),
  ESCAPED("001C"), ESCAPED("001D"), ESCAPED("001E"), ESCAPED("001F"),
  ESCAPED("0020"),
  ESCAPED("0022"), /* " */
  ESCAPED("003C"), /* < */
  ESCAPED("003E"), /* > */
  ESCAPED("005C"), /* \ */
  ESCAPED("005E"), /* ^ */
  ESCAPED("0060"), /* ` */
  ESCAPED("007B"), /* { */
  ESCAPED("007C"), /* | */
  ESCAPED("007D"), /* } */

  REJECTED("Escaped with 8 digits",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\U0000007Cb> }",
           NOT_ALLOWED "U+007C"),
  REJECTED("Escaped first character", "SELECT * WHERE { ?s ?p <\\u0020a> }",
           NOT_ALLOWED "U+0020"),
  REJECTED("Escaped last character", "SELECT * WHERE { ?s ?p <a\\u003E> }",
           NOT_ALLOWED "U+003E"),
  REJECTED("Escaped after a non-ASCII character",
           "SELECT * WHERE { ?s ?p <\xc3\xa9\\u00E9\\u0020> }",
           NOT_ALLOWED "U+0020"),
  REJECTED("Two bad IRI references give one error",
           "SELECT * WHERE { ?s ?p <a\\u0020b> . ?s ?p <a\\u003Cb> }",
           NOT_ALLOWED "U+0020"),
  REJECTED("Escaped backslash",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\\\b> }",
           NOT_ALLOWED "U+005C"),

  REJECTED("Escaped with lower-case digits",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\u007cb> }",
           NOT_ALLOWED "U+007C"),

  /* Issue #137: malformed escapes must fail before IRI character checks. */
  REJECTED("Escape one digit short",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\u002> }",
           "u over end of line"),
  REJECTED("Long escape one digit short",
           "SELECT * WHERE { ?s ?p <urn:a\\U0000041> }",
           "U over end of line"),
  MALFORMED("\\uZ041", BAD_ESCAPE4),
  MALFORMED("\\u0Z41", BAD_ESCAPE4),
  MALFORMED("\\u04Z1", BAD_ESCAPE4),
  MALFORMED("\\u041Z", BAD_ESCAPE4),
  MALFORMED("\\u2zzz", BAD_ESCAPE4),
  MALFORMED("\\u0x41", BAD_ESCAPE4),
  MALFORMED("\\u+041", BAD_ESCAPE4),
  MALFORMED("\\u-000", BAD_ESCAPE4),
  MALFORMED("\\UZ0000041", BAD_ESCAPE8),
  MALFORMED("\\U000Z0041", BAD_ESCAPE8),
  MALFORMED("\\U0000041Z", BAD_ESCAPE8),
  MALFORMED("\\U0X000041", BAD_ESCAPE8),
  MALFORMED("\\U+0000041", BAD_ESCAPE8),
  MALFORMED("\\U-0000000", BAD_ESCAPE8),
  MALFORMED("\\U00110000", "Illegal Unicode character"),
  REJECTED("Escape with spaces",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\u  41b> }",
           LITERAL("0020")),
  REJECTED("Long escape with spaces",
           "SELECT * WHERE { ?s ?p <urn:a\\U 0000041b> }",
           LITERAL("0020")),
  REJECTED("Malformed double-quoted string escape",
           "SELECT * WHERE { ?s ?p \"a\\u041Zb\" }", BAD_ESCAPE4),
  REJECTED("Malformed single-quoted string escape",
           "SELECT * WHERE { ?s ?p 'a\\U0x000041b' }", BAD_ESCAPE8),
  REJECTED("Whitespace in a long double-quoted string escape",
           "SELECT * WHERE { ?s ?p \"\"\"a\\u 041b\"\"\" }", BAD_ESCAPE4),
  REJECTED("Sign in a long single-quoted string escape",
           "SELECT * WHERE { ?s ?p '''a\\U+0000041b''' }", BAD_ESCAPE8),
  REJECTED("Malformed variable escape",
           "SELECT * WHERE { ?s ?p ?a\\u041Zb }", BAD_ESCAPE4),
  REJECTED("Malformed blank node escape",
           "SELECT * WHERE { _:a\\U0000041Zb ?p ?o }", BAD_ESCAPE8),

  RAW("0001", "\001"), RAW("0002", "\002"), RAW("0003", "\003"),
  RAW("0004", "\004"), RAW("0005", "\005"), RAW("0006", "\006"),
  RAW("0007", "\007"), RAW("0008", "\010"), RAW("0009", "\011"),
  RAW("000A", "\012"), RAW("000B", "\013"), RAW("000C", "\014"),
  RAW("000D", "\015"), RAW("000E", "\016"), RAW("000F", "\017"),
  RAW("0010", "\020"), RAW("0011", "\021"), RAW("0012", "\022"),
  RAW("0013", "\023"), RAW("0014", "\024"), RAW("0015", "\025"),
  RAW("0016", "\026"), RAW("0017", "\027"), RAW("0018", "\030"),
  RAW("0019", "\031"), RAW("001A", "\032"), RAW("001B", "\033"),
  RAW("001C", "\034"), RAW("001D", "\035"), RAW("001E", "\036"),
  RAW("001F", "\037"), RAW("0020", " "),
  RAW("0022", "\""), RAW("003C", "<"), RAW("005E", "^"), RAW("0060", "`"),
  RAW("007B", "{"), RAW("007C", "|"), RAW("007D", "}"),
  REJECTED("Literal double quote after a backslash",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\\"b> }",
           LITERAL("0022")),
  REJECTED("Literal >", "SELECT * WHERE { ?s ?p <http://example.org/a>b> }",
           "SPARQL syntax error at 'b'"),
  REJECTED("Literal backslash",
           "SELECT * WHERE { ?s ?p <http://example.org/a\\b> }",
           "Illegal string escape \\b"),
  REJECTED("Literal space in a function name",
           "SELECT * WHERE { ?s ?p ?o FILTER(<http://example.org/a b>(?o)) }",
           LITERAL("0020")),
  REJECTED("Literal space in BASE",
           "BASE <http://example.org/a b> SELECT * WHERE { ?s ?p ?o }",
           LITERAL("0020")),
  REJECTED("Two bad literal IRI references give one error",
           "SELECT * WHERE { ?s ?p <a b> . ?s ?p <a{b}> }", LITERAL("0020")),
  REJECTED("Less-than before a function name",
           "SELECT * WHERE { ?a ?p ?b FILTER(?a<abs(?b) && ?a > 1) }",
           LITERAL("0020")),
  /* "<" is an operator here so the parser reports the error */
  REJECTED("Literal space after a non-letter",
           "SELECT * WHERE { ?s ?p </a b> }", "syntax error"),
  REJECTED("Literal first character", "SELECT * WHERE { ?s ?p <{a> }",
           "syntax error"),

  POSITION("subject", "SELECT * WHERE { " BAD " ?p ?o }"),
  POSITION("predicate", "SELECT * WHERE { ?s " BAD " ?o }"),
  POSITION("object", "SELECT * WHERE { ?s ?p " BAD " }"),
  POSITION("datatype in a triple pattern",
           "SELECT * WHERE { ?s ?p \"v\"^^" BAD " }"),
  POSITION("datatype in an expression",
           "SELECT * WHERE { ?s ?p ?o FILTER(?o = \"v\"^^" BAD ") }"),
  POSITION("term in an expression",
           "SELECT * WHERE { ?s ?p ?o FILTER(?o = " BAD ") }"),
  POSITION("function name",
           "SELECT * WHERE { ?s ?p ?o FILTER(" BAD "(?o)) }"),
  POSITION("ORDER BY function name",
           "SELECT * WHERE { ?s ?p ?o } ORDER BY " BAD "(?o)"),
  POSITION("GRAPH", "SELECT * WHERE { GRAPH " BAD " { ?s ?p ?o } }"),
  POSITION("SERVICE", "SELECT * WHERE { SERVICE " BAD " { ?s ?p ?o } }"),
  POSITION("FROM", "SELECT * FROM " BAD " WHERE { ?s ?p ?o }"),
  POSITION("FROM NAMED", "SELECT * FROM NAMED " BAD " WHERE { ?s ?p ?o }"),
  POSITION("BASE", "BASE " BAD " SELECT * WHERE { ?s ?p ?o }"),
  POSITION("PREFIX", "PREFIX x: " BAD " SELECT * WHERE { ?s ?p ?o }"),
  POSITION("PREFIX used by a prefixed name",
           "PREFIX x: " BAD " SELECT * WHERE { ?s ?p x:c }"),
  POSITION("VALUES in a group", "SELECT * WHERE { VALUES ?x { " BAD " } }"),
  POSITION("VALUES row", "SELECT * WHERE { VALUES (?x) { (" BAD ") } }"),
  POSITION("VALUES after WHERE",
           "SELECT * WHERE { ?s ?p ?o } VALUES ?s { " BAD " }"),
  POSITION("DESCRIBE", "DESCRIBE " BAD),
  POSITION("CONSTRUCT template",
           "CONSTRUCT { ?s ?p " BAD " } WHERE { ?s ?p ?o }"),
  POSITION("INSERT DATA", "INSERT DATA { <s> <p> " BAD " }"),
  POSITION("INSERT DATA GRAPH",
           "INSERT DATA { GRAPH " BAD " { <s> <p> <o> } }"),
  POSITION("DELETE DATA", "DELETE DATA { <s> <p> " BAD " }"),
  POSITION("WITH", "WITH " BAD " DELETE { ?s ?p ?o } WHERE { ?s ?p ?o }"),
  POSITION("USING",
           "DELETE { ?s ?p ?o } USING " BAD " WHERE { ?s ?p ?o }"),
  POSITION("USING NAMED",
           "DELETE { ?s ?p ?o } USING NAMED " BAD " WHERE { ?s ?p ?o }"),
  POSITION("LOAD", "LOAD " BAD),
  POSITION("LOAD INTO GRAPH", "LOAD <a> INTO GRAPH " BAD),
  POSITION("CLEAR GRAPH", "CLEAR GRAPH " BAD),
  POSITION("DROP GRAPH", "DROP GRAPH " BAD),
  POSITION("CREATE GRAPH", "CREATE GRAPH " BAD),
  POSITION("ADD", "ADD " BAD " TO <b>"),
  POSITION("MOVE", "MOVE <a> TO " BAD),
  POSITION("COPY", "COPY <a> TO " BAD),

  /* These were already rejected by the check on local names */
  PREFIXED("space", "\\u0020", "Invalid SPARQL local name"),
  PREFIXED("NUL", "\\u0000", "Invalid SPARQL local name"),
  PREFIXED(">", "\\u003E", "Invalid SPARQL local name"),
  PREFIXED("backslash", "\\\\", "Invalid SPARQL local name"),
  PREFIXED("malformed escape", "\\u041Z", BAD_ESCAPE4),

  ACCEPTED("literal non-ASCII", "<http://example.org/\xc3\xa9\xe2\x82\xac>",
           "<http://example.org/\\u00E9\\u20AC>"),
  ACCEPTED("escaped non-ASCII",
           "<http://example.org/\\u00E9\\u20AC\\U0001F600>",
           "<http://example.org/\\u00E9\\u20AC\\U0001F600>"),
  ACCEPTED("lower-case escapes",
           "<http://example.org/\\u00e9\\u20ac\\U0001f600>",
           "<http://example.org/\\u00E9\\u20AC\\U0001F600>"),
  /* Control characters above U+0020 and no-break space are allowed */
  ACCEPTED("literal U+007F, U+0085 and U+00A0",
           "<http://example.org/\177\xc2\x85\xc2\xa0>",
           "<http://example.org/\\u007F\\u0085\\u00A0>"),
  ACCEPTED("escaped U+007F, U+0085 and U+00A0",
           "<http://example.org/\\u007F\\u0085\\u00A0>",
           "<http://example.org/\\u007F\\u0085\\u00A0>"),
  ACCEPTED("escaped ASCII", "<http://example.org/\\u0041\\u0021\\u003D>",
           "<http://example.org/A!=>"),
  ACCEPTED("text after both escape widths", "<urn:a\\u0041b\\U00000042c>",
           "<urn:aAbBc>"),
  ACCEPTED("percent-escapes keep their case",
           "<http://example.org/%20%3c%3E%c3%A9>",
           "<http://example.org/%20%3c%3E%c3%A9>"),
  ACCEPTED("other punctuation",
           "<http://example.org/a;b=(1),'2'*[3]~$&?q=1#f>",
           "<http://example.org/a;b=(1),'2'*[3]~$&?q=1#f>"),
  ACCEPTED("empty", "<>", "<http://example.org/dir/file>"),
  ACCEPTED("relative", "<a>", "<http://example.org/dir/a>"),
  ACCEPTED("relative parent", "<../a>", "<http://example.org/a>"),
  ACCEPTED("relative query", "<?q=1>", "<http://example.org/dir/file?q=1>"),
  ACCEPTED("relative fragment", "<#f>", "<http://example.org/dir/file#f>"),
  ACCEPTED("one escaped character", "<\\u0078>", "<http://example.org/dir/x>"),
  EXPLICIT("Accepted: prefixed name with an escape", "?x",
           "{ VALUES ?x { :\\u00E9b } }", "?x\n<http://example.org/\\u00E9b>\n"),
  EXPLICIT("Accepted: string with text after both escape widths", "?x",
           "{ VALUES ?x { \"a\\u0041b\\U00000042c\" } }", "?x\n\"aAbBc\"\n"),

  COMPARED("?a<?b"),
  COMPARED("?a < ?b && ?c > ?d"),
  COMPARED("?a<?b && ?c>?d"),
  COMPARED("?a<?b||?d>?c"),
  COMPARED("?a<=?b && ?c>=?d"),
  COMPARED("?a<2 && 3>2"),
  /* Only the first character stops these from being IRI references */
  COMPARED("?a<\n?b&&?c>?d"),
  COMPARED("?a<\t?b&&?c>?d"),
  EXPLICIT("Operator: less-than before a string", "?a",
           "{ VALUES (?a ?c) { (\"w\" \"z\") (\"y\" \"z\") } "
           "FILTER(?a<\"x\"&&?c>\"y\") }", "?a\n\"w\"\n"),
  TEST_END
};
