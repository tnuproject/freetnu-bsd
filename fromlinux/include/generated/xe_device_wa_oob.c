/* FreeTNU: which chips need which of the workarounds that are not register settings
 * but conditions in the code of the Xe driver: those of the whole device.
 * MIT licence, made with the generator of the driver in Linux. */
{ XE_RTP_NAME("15015404425"),
  XE_RTP_RULES(    PLATFORM(LUNARLAKE), OR,
	PLATFORM(PANTHERLAKE)) },
