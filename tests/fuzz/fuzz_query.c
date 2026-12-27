/* fuzz_query.c - generic libFuzzer harness for Rasqal query parsing
 *
 * Compile with -DFUZZ_QUERY_LANGUAGE=\"sparql\" (or \"sparql10\", etc.)
 * to produce a query-language-specific fuzz target.
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#include <rasqal.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifndef FUZZ_QUERY_LANGUAGE
#error "Define FUZZ_QUERY_LANGUAGE to the rasqal query language name (e.g. \"sparql\")"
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
  unsigned char *query_buf = NULL;
  rasqal_query *query = NULL;
  int rc;

  query_buf = (unsigned char *)malloc(size + 1);
  if(!query_buf)
    return 0;

  if(size > 0)
    memcpy(query_buf, data, size);
  query_buf[size] = '\0';

  query = rasqal_new_query(world, FUZZ_QUERY_LANGUAGE, NULL);
  if(!query) {
    free(query_buf);
    return 0;
  }

  rasqal_query_set_feature(query, RASQAL_FEATURE_NO_NET, 1);
  rasqal_query_set_feature(query, RASQAL_FEATURE_RAND_SEED, 1);

  rc = rasqal_query_prepare(query, query_buf, base_uri);
  if(!rc) {
    void *out_string = NULL;
    size_t out_length = 0;
    raptor_iostream *iostr;

    iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                          &out_string, &out_length, NULL);
    if(iostr) {
      (void)rasqal_query_write(iostr, query, NULL, base_uri);
      raptor_free_iostream(iostr);
      if(out_string)
        raptor_free_memory(out_string);
    }
  }

  rasqal_free_query(query);
  free(query_buf);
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
