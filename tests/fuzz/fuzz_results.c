/* fuzz_results.c - generic libFuzzer harness for Rasqal query results readers
 *
 * Compile with -DFUZZ_RESULTS_FORMAT_NAME=\"xml\" (or \"srj\", \"csv\",
 * \"tsv\", \"rdfxml\", \"turtle\") to produce a format-specific fuzz target.
 * Define -DFUZZ_RESULTS_TEST_BOOLEAN=1 for formats that also support
 * reading boolean results.
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#include <rasqal.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifndef FUZZ_RESULTS_FORMAT_NAME
#error "Define FUZZ_RESULTS_FORMAT_NAME to the rasqal results format name (e.g. \"xml\")"
#endif

static rasqal_world *world = NULL;
static raptor_world *raptor_world_ptr = NULL;
static raptor_uri *base_uri = NULL;

static void
noop_log_handler(void *user_data, raptor_log_message *message)
{
  (void)user_data;
  (void)message;
}

static void
fuzz_read_results(rasqal_query_results_type type, void *buf, size_t size)
{
  rasqal_query_results *results = NULL;
  rasqal_query_results_formatter *formatter = NULL;
  raptor_iostream *iostr = NULL;
  int rc;

  results = rasqal_new_query_results2(world, NULL, type);
  if(!results)
    return;

  formatter = rasqal_new_query_results_formatter(world,
                                                 FUZZ_RESULTS_FORMAT_NAME,
                                                 NULL, NULL);
  if(!formatter) {
    rasqal_free_query_results(results);
    return;
  }

  iostr = raptor_new_iostream_from_string(raptor_world_ptr, buf, size);
  if(!iostr) {
    rasqal_free_query_results_formatter(formatter);
    rasqal_free_query_results(results);
    return;
  }

  rc = rasqal_query_results_formatter_read(world, iostr, formatter,
                                           results, base_uri);
  raptor_free_iostream(iostr);

  if(!rc) {
    void *out_string = NULL;
    size_t out_length = 0;
    raptor_iostream *out_iostr;

    if(type == RASQAL_QUERY_RESULTS_BOOLEAN)
      (void)rasqal_query_results_get_boolean(results);

    out_iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                              &out_string, &out_length, NULL);
    if(out_iostr) {
      (void)rasqal_query_results_formatter_write(out_iostr, formatter,
                                                 results, base_uri);
      raptor_free_iostream(out_iostr);
      if(out_string)
        raptor_free_memory(out_string);
    }
  }

  rasqal_free_query_results_formatter(formatter);
  rasqal_free_query_results(results);
}

int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int
LLVMFuzzerInitialize(int *argc, char ***argv)
{
  (void)argc;
  (void)argv;

  world = rasqal_new_world();
  if(!world)
    return 1;

  if(rasqal_world_open(world))
    return 1;

  rasqal_world_set_log_handler(world, NULL, noop_log_handler);

  raptor_world_ptr = rasqal_world_get_raptor(world);
  if(!raptor_world_ptr)
    return 1;

  base_uri = raptor_new_uri(raptor_world_ptr,
                            (const unsigned char *)"http://example.invalid/base");
  if(!base_uri)
    return 1;

  return 0;
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static unsigned char empty_buf[1] = { 0 };
  unsigned char *buf = empty_buf;

  if(size > 0) {
    buf = (unsigned char *)malloc(size);
    if(!buf)
      return 0;
    memcpy(buf, data, size);
  }

  fuzz_read_results(RASQAL_QUERY_RESULTS_BINDINGS, buf, size);

#ifdef FUZZ_RESULTS_TEST_BOOLEAN
  fuzz_read_results(RASQAL_QUERY_RESULTS_BOOLEAN, buf, size);
#endif

  if(size > 0)
    free(buf);

  return 0;
}

#if !defined(RASQAL_USE_LIBFUZZER)
int
main(void)
{
  /* Built without a fuzzer runtime; nothing to do. */
  return 0;
}
#endif
