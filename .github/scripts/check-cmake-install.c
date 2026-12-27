#include <rasqal.h>

int
main(void)
{
  rasqal_world* world = rasqal_new_world();
  raptor_uri* uri = NULL;

  if(!world)
    return 1;

  if(!rasqal_world_open(world))
    uri = raptor_new_uri(rasqal_world_get_raptor(world),
                        (const unsigned char*)"urn:rasqal:install-test");
  if(!uri) {
    rasqal_free_world(world);
    return 1;
  }

  raptor_free_uri(uri);
  rasqal_free_world(world);
  return 0;
}
