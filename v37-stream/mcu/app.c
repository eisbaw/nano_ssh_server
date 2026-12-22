/*
 * app.c - the program around a core for mcu_size.sh: initialise, then
 * serve connections for ever.  Together with plat.c it is linked once
 * with a core and once with stub.c; the difference between the two
 * images is what the core costs on the target, the C library and
 * compiler runtime routines it pulls in included.
 */
void nanossh_init(void);
void nanossh_serve(void);

int main(void)
{
	nanossh_init();
	for (;;)
		nanossh_serve();
}
