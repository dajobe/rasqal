/* Allocation failure tests for SPARQL protocol results. */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#include <stdio.h>
#include <stdlib.h>

#include "rasqal.h"
#include "rasqal_internal.h"

static int fail_allocation;
static int fail_push;
static int allocations;
static int pushes;
static rasqal_rowsource* reader;

raptor_sequence* rasqal_result_sequence_new(raptor_data_free_handler,
                                            raptor_data_print_handler);
int rasqal_result_sequence_push(raptor_sequence*, rasqal_row*);

raptor_sequence*
rasqal_result_sequence_new(raptor_data_free_handler free_handler,
                           raptor_data_print_handler print_handler)
{
  allocations++;
  if(fail_allocation)
    return NULL;

  return raptor_new_sequence(free_handler, print_handler);
}


int
rasqal_result_sequence_push(raptor_sequence* sequence, rasqal_row* row)
{
  pushes++;
  if(pushes == fail_push) {
    reader = rasqal_new_rowsource_from_rowsource(row->rowsource);
    /* A failed raptor_sequence_push consumes the row via its free handler. */
    rasqal_row_free_handler(row);
    return 1;
  }

  return raptor_sequence_push(sequence, row);
}


static int
test_service_results(rasqal_world* world, raptor_uri* uri,
                     int allocation_failure, int failing_push,
                     int expected_pushes)
{
  rasqal_service* service = rasqal_new_service(world, uri, NULL, NULL);
  rasqal_query_results* results;
  int failed;

  if(!service)
    return 1;

  fail_allocation = allocation_failure;
  fail_push = failing_push;
  allocations = 0;
  pushes = 0;
  reader = NULL;
  results = rasqal_service_execute(service);

  failed = (!!results != !(allocation_failure || failing_push) ||
            allocations != 1 || pushes != expected_pushes);
  if(results)
    rasqal_free_query_results(results);

  /* Only the test's reference should remain after the failed push. */
  if(failing_push && (!reader || reader->usage != 1))
    failed = 1;
  if(reader)
    rasqal_free_rowsource(reader);

  rasqal_free_service(service);
  if(failed)
    fprintf(stderr, "Unexpected service result with allocation failure %d, "
            "failing push %d (%d allocation attempts, %d pushes)\n",
            allocation_failure, failing_push, allocations, pushes);

  return failed;
}


int
main(void)
{
  const char* filename = getenv("SERVICE_RESULTS_FILE");
  rasqal_world* world = rasqal_new_world();
  unsigned char* uri_string = NULL;
  raptor_uri* uri = NULL;
  int failed = 1;

  if(filename && world && !rasqal_world_open(world)) {
    uri_string = raptor_uri_filename_to_uri_string(filename);
    if(uri_string)
      uri = raptor_new_uri(rasqal_world_get_raptor(world), uri_string);
    if(uri) {
      failed = test_service_results(world, uri, 0, 0, 3);
      failed |= test_service_results(world, uri, 1, 0, 0);
      failed |= test_service_results(world, uri, 0, 2, 2);
      raptor_free_uri(uri);
    }
  }

  if(uri_string)
    raptor_free_memory(uri_string);
  if(world)
    rasqal_free_world(world);

  return failed;
}
