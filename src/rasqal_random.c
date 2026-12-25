/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_random.c - Rasqal RDF Query random functions
 *
 * Copyright (C) 2011, David Beckett http://www.dajobe.org/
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
 * 
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#ifdef HAVE_STDINT_H
#include <stdint.h>
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
#ifdef HAVE_ERRNO_H
#include <errno.h>
#endif
#ifdef HAVE_FCNTL_H
#include <fcntl.h>
#endif
#ifdef HAVE_SYS_RANDOM_H
#include <sys/random.h>
#endif
#ifdef WIN32
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif
#endif
#ifdef RANDOM_ALGO_GMP_RAND
#ifdef HAVE_GMP_H
#include <gmp.h>
#endif
#define RANDOM_ALGO_BITS 32
#endif
#ifdef RANDOM_ALGO_MTWIST
#include <mtwist_config.h>
#include <mtwist.h>
#endif

#include "rasqal.h"
#include "rasqal_internal.h"


/* Choose the operating system entropy sources that can be used.
 *
 * When there are several, a source that fails when called, such as
 * getrandom() on a kernel older than the C library, is followed by the
 * next one. arc4random_buf() cannot report a failure and may abort the
 * process instead, so it is used only without the sources before it.
 */
#ifdef WIN32
#define RASQAL_ENTROPY_BCRYPT 1
#else
#if defined(HAVE_GETRANDOM) && defined(HAVE_SYS_RANDOM_H)
#define RASQAL_ENTROPY_GETRANDOM 1
#endif
#ifdef HAVE_GETENTROPY
#define RASQAL_ENTROPY_GETENTROPY 1
#endif
#if defined(HAVE_ARC4RANDOM_BUF) && !defined(RASQAL_ENTROPY_GETRANDOM) && !defined(RASQAL_ENTROPY_GETENTROPY)
#define RASQAL_ENTROPY_ARC4RANDOM 1
#endif
#if defined(HAVE_FCNTL_H) && defined(HAVE_UNISTD_H) && !defined(RASQAL_ENTROPY_ARC4RANDOM)
#define RASQAL_ENTROPY_URANDOM 1
#endif
#endif


#ifndef STANDALONE
/*
 * rasqal_random_get_system_seed
 * @random_object: evaluation context
 *
 * INTERNAL - get a 32 bit unsigned integer random seed based on system sources
 *
 * Return value: seed with only lower 32 bits valid
 */
unsigned int
rasqal_random_get_system_seed(rasqal_world *world)
{
  /* SOURCE 1: processor clock ticks since process started */
  uint32_t a = (uint32_t)clock();
  /* SOURCE 2: unix time in seconds since epoch */
  uint32_t b = (uint32_t)time(NULL);
  uint32_t c;
#ifdef HAVE_UNISTD_H
  /* SOURCE 3: process ID (on unix) */
  c = RASQAL_GOOD_CAST(uint32_t, getpid());
#else
  c = 0;
#endif
  
  /* Mix seed sources using public domain code from
   * http://www.burtleburtle.net/bob/c/lookup3.c
   */

#define rot(x,k) (((x)<<(k)) | ((x)>>(32-(k))))
  
  /* inlined mix(a, b, c) macro */
  a -= c;  a ^= rot(c, 4);  c += b;
  b -= a;  b ^= rot(a, 6);  a += c;
  c -= b;  c ^= rot(b, 8);  b += a;
  a -= c;  a ^= rot(c,16);  c += b;
  b -= a;  b ^= rot(a,19);  /* a += c; */ /* CLANG: not needed because of below */
  c -= b;  c ^= rot(b, 4);  /* b += a; */ /* CLANG: last calculation not needed */

  /* Good as long as sizeof(unsigned int) >= sizeof(uint32_t) */
  return RASQAL_GOOD_CAST(unsigned int, c);
}


#ifdef RASQAL_ENTROPY_GETRANDOM
/* Fill a buffer using getrandom(); returns non-0 on failure */
static int
rasqal_random_read_getrandom(unsigned char* buffer, size_t len)
{
  while(len > 0) {
    ssize_t n = getrandom(buffer, len, 0);

    if(n < 0 && errno == EINTR)
      continue;
    if(n <= 0)
      return 1;

    buffer += n;
    len -= RASQAL_GOOD_CAST(size_t, n);
  }

  return 0;
}
#endif


#ifdef RASQAL_ENTROPY_GETENTROPY
/* The most that one getentropy() call can return */
#define RASQAL_GETENTROPY_MAX 256

/* Fill a buffer using getentropy(); returns non-0 on failure */
static int
rasqal_random_read_getentropy(unsigned char* buffer, size_t len)
{
  while(len > 0) {
    size_t n = (len > RASQAL_GETENTROPY_MAX) ? RASQAL_GETENTROPY_MAX : len;

    if(getentropy(buffer, n))
      return 1;

    buffer += n;
    len -= n;
  }

  return 0;
}
#endif


#ifdef RASQAL_ENTROPY_URANDOM
/* Fill a buffer from /dev/urandom; returns non-0 on failure */
static int
rasqal_random_read_urandom(unsigned char* buffer, size_t len)
{
  int flags = O_RDONLY;
  int fd;

#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif

  do {
    fd = open("/dev/urandom", flags);
  } while(fd < 0 && errno == EINTR);
  if(fd < 0)
    return 1;

  while(len > 0) {
    ssize_t n = read(fd, buffer, len);

    if(n < 0 && errno == EINTR)
      continue;
    if(n <= 0)
      break;

    buffer += n;
    len -= RASQAL_GOOD_CAST(size_t, n);
  }

  close(fd);
  return (len > 0);
}
#endif


#ifdef RASQAL_RANDOM_FAIL_TEST
/* Non-0 to make rasqal_random_get_system_bytes() fail */
int rasqal_random_fail_test_enabled = 0;
/* Number of calls that were made to fail */
int rasqal_random_fail_test_count = 0;
#endif


/*
 * rasqal_random_get_system_bytes:
 * @buffer: buffer to fill
 * @len: number of bytes to write to @buffer
 *
 * INTERNAL - Fill a buffer with random bytes from the operating system
 *
 * The bytes do not depend on any #rasqal_random or its seed. There is
 * deliberately no fallback to a seeded generator: on failure the buffer
 * content must not be used.
 *
 * Return value: non-0 on failure
 */
int
rasqal_random_get_system_bytes(unsigned char* buffer, size_t len)
{
#ifdef RASQAL_RANDOM_FAIL_TEST
  if(rasqal_random_fail_test_enabled) {
    rasqal_random_fail_test_count++;
    return 1;
  }
#endif

#ifdef RASQAL_ENTROPY_BCRYPT
  /* This returns an NTSTATUS, which is negative on failure */
  if(BCryptGenRandom(NULL, buffer, RASQAL_GOOD_CAST(ULONG, len),
                     BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0)
    return 0;
#endif

#ifdef RASQAL_ENTROPY_GETRANDOM
  if(!rasqal_random_read_getrandom(buffer, len))
    return 0;
#endif

#ifdef RASQAL_ENTROPY_GETENTROPY
  if(!rasqal_random_read_getentropy(buffer, len))
    return 0;
#endif

#ifdef RASQAL_ENTROPY_ARC4RANDOM
  arc4random_buf(buffer, len);
  return 0;
#else

#ifdef RASQAL_ENTROPY_URANDOM
  if(!rasqal_random_read_urandom(buffer, len))
    return 0;
#endif

  return 1;
#endif
}


/*
 * rasqal_new_random:
 * @world: world object
 *
 * INTERNAL - Constructor - create a new random number generator
 *
 * Return value: new rasqal_random or NULL on failure
 */
rasqal_random*
rasqal_new_random(rasqal_world* world)
{
  rasqal_random* r;
  
  r = RASQAL_CALLOC(rasqal_random*, 1, sizeof(*r));
  if(!r)
    return NULL;
  
  r->world = world;
#ifdef RANDOM_ALGO_RANDOM_R
  r->data = RASQAL_CALLOC(struct random_data*,
                          1, sizeof(struct random_data));
  if(!r->data) {
    RASQAL_FREE(rasqal_random*, r);
    return NULL;
  }
#endif  

#ifdef RANDOM_ALGO_GMP_RAND
  r->data = RASQAL_CALLOC(gmp_randstate_t*, 1, sizeof(gmp_randstate_t));
  gmp_randinit_default(*(gmp_randstate_t*)r->data);
#endif

#ifdef RANDOM_ALGO_MTWIST
  r->data = mtwist_new();
#endif

  if(r)
    rasqal_random_seed(r, rasqal_random_get_system_seed(r->world));

  return r;
}


/*
 * rasqal_free_random:
 * @random_object: evaluation context
 *
 * INTERNAL - Destructor - Destroy a random number generator
 */
void
rasqal_free_random(rasqal_random *random_object)
{
#ifdef RANDOM_ALGO_RANDOM_R
  if(random_object->data)
    RASQAL_FREE(struct random_data*, random_object->data);
#endif  

#ifdef RANDOM_ALGO_RANDOM
  if(random_object->data)
    setstate(RASQAL_GOOD_CAST(char*, random_object->data));
#endif

#ifdef RANDOM_ALGO_GMP_RAND
  if(random_object->data)
    RASQAL_FREE(gmp_randstate_t*, random_object->data);
#endif  

#ifdef RANDOM_ALGO_MTWIST
  mtwist_free((mtwist*)random_object->data);
#endif

  RASQAL_FREE(rasqsal_random*, random_object);
}


/*
 * rasqal_random_seed:
 * @random_object: evaluation context
 * @seed: 32 bits of seed
 *
 * INTERNAL - Initialize the random number generator with a seed
 *
 * Return value: non-0 on failure
 */
int
rasqal_random_seed(rasqal_random *random_object, unsigned int seed)
{
  int rc = 0;
  
#ifdef RANDOM_ALGO_RANDOM_R
  rc = initstate_r(seed, random_object->state, RASQAL_RANDOM_STATE_SIZE,
                   (struct random_data*)random_object->data);
#endif

#ifdef RANDOM_ALGO_RANDOM
  random_object->data = (void*)initstate(seed,
                                         random_object->state,
                                         RASQAL_RANDOM_STATE_SIZE);
#endif

#ifdef RANDOM_ALGO_RAND_R
  random_object->seed = seed;
#endif

#ifdef RANDOM_ALGO_RAND
  srand(seed);
#endif

#ifdef RANDOM_ALGO_GMP_RAND
  gmp_randseed_ui(*(gmp_randstate_t*)random_object->data, (unsigned long)seed);
#endif  

#ifdef RANDOM_ALGO_MTWIST
  mtwist_init((mtwist*)random_object->data, (unsigned long)seed);
#endif

  return rc;
}


/*
 * rasqal_random_irand:
 * @random_object: evaluation context
 *
 * INTERNAL - Get a random int from the random number generator
 *
 * Return value: random integer in the range 0 to RAND_MAX inclusive; [0, RAND_MAX]
 */
int
rasqal_random_irand(rasqal_random *random_object)
{
  int r;
#ifdef RANDOM_ALGO_RANDOM_R
  int32_t result;
#endif
#ifdef RANDOM_ALGO_RANDOM
  char *old_state;
#endif
#ifdef RANDOM_ALGO_GMP_RAND
  mpz_t rand_max_gmp;
  mpz_t iresult;
#endif

  /* results of all these functions is an integer or long in the
   * range 0...RAND_MAX inclusive
   */

#ifdef RANDOM_ALGO_RANDOM_R
  result = 0;
  random_r((struct random_data*)random_object->data, &result);
  /* Good if int is 32 bits or larger */
  r = RASQAL_GOOD_CAST(int, result);
#endif  

#ifdef RANDOM_ALGO_RANDOM
  old_state = setstate(random_object->state);
  r = RASQAL_GOOD_CAST(int, random());
  setstate(old_state);
#endif  

#ifdef RANDOM_ALGO_RAND_R
  r = rand_r(&random_object->seed);
#endif

#ifdef RANDOM_ALGO_RAND
  r = rand();
#endif

#ifdef RANDOM_ALGO_GMP_RAND
  /* This could be init/cleared once in random state */
  mpz_init_set_ui(rand_max_gmp, 1 + (unsigned long)RAND_MAX);

  mpz_init(iresult);
  mpz_urandomm(iresult, *(gmp_randstate_t*)random_object->data, rand_max_gmp);
  /* cast from unsigned long to unsigned int; we know above that the max
   * size is RAND_MAX so it will fit
   */
  r = RASQAL_GOOD_CAST(unsigned int, mpz_get_ui(iresult));
  mpz_clear(iresult);

  mpz_clear(rand_max_gmp);
#endif  

#ifdef RANDOM_ALGO_MTWIST
  /* cast from unsigned long to int but max size is RAND_MAX
   * so it will fit
   */
  r = RASQAL_GOOD_CAST(int, mtwist_u32rand((mtwist*)random_object->data));
#endif

  return r;
}


/*
 * rasqal_random_drand:
 * @random_object: evaluation context
 *
 * INTERNAL - Get a random double from the random number generator
 *
 * Return value: random double in the range 0.0 inclusive to 1.0 exclusive; [0.0, 1.0)
 */
double
rasqal_random_drand(rasqal_random *random_object)
{
#ifdef RANDOM_ALGO_GMP_RAND
  mpf_t fresult;
#else
#ifdef RANDOM_ALGO_MTWIST
#else
  int r;
#endif
#endif
  double d;
  
#ifdef RANDOM_ALGO_GMP_RAND
  mpf_init(fresult);
  mpf_urandomb(fresult, *(gmp_randstate_t*)random_object->data, 
               RANDOM_ALGO_BITS);
  d = mpf_get_d(fresult);
  mpf_clear(fresult);
#else
#ifdef RANDOM_ALGO_MTWIST
  d = mtwist_drand((mtwist*)random_object->data);
#else
  r = rasqal_random_irand(random_object);
  d = r / (double)(RAND_MAX + 1.0);
#endif
#endif

  return d;
}


#endif /* not STANDALONE */


#ifdef STANDALONE
#include <stdio.h>

int main(int argc, char *argv[]);


#define NTESTS 20

int
main(int argc, char *argv[])
{
  rasqal_world* world;
  const char *program = rasqal_basename(argv[0]);
  int failures = 0;
  rasqal_random* r = NULL;
  int test;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    failures++;
    goto tidy;
  }
    
  r = rasqal_new_random(world);
  if(!r) {
    fprintf(stderr, "%s: rasqal_new_random() failed\n", program);
    failures++;
    goto tidy;
  }

  rasqal_random_seed(r, 54321);
    
  for(test = 0; test < NTESTS; test++) {
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      int v;

      v = rasqal_random_irand(r);
      fprintf(stderr, "%s: Test %3d  value: %10d\n", program, test, v);
    } else {
      (void)rasqal_random_irand(r);
    }
#else
    (void)rasqal_random_irand(r);
#endif
  }

  for(test = 0; test < NTESTS; test++) {
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      double d;

      d = rasqal_random_drand(r);
      fprintf(stderr, "%s: Test %3d  value: %10f\n", program, test, d);
    } else {
      (void)rasqal_random_drand(r);
    }
#else
    (void)rasqal_random_drand(r);
#endif
  }

  tidy:
  if(r)
    rasqal_free_random(r);

  rasqal_free_world(world);

  return failures;
}
#endif /* STANDALONE */
