/* GNU ld expresses XOR using OR, AND and complement. */
jam_victim_masked = (ABSOLUTE(victim_main) | jam_victim_mask)
                    & ~(ABSOLUTE(victim_main) & jam_victim_mask);
jam_attacker_masked = (ABSOLUTE(attacker_main) | jam_attacker_mask)
                      & ~(ABSOLUTE(attacker_main) & jam_attacker_mask);
