// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#include "skill_vending.hpp"

#include "map/intif.hpp"
#include "map/pc.hpp"

SkillVending::SkillVending() : SkillImpl(MC_VENDING) {
}

void SkillVending::castendNoDamageId(block_list *src, block_list *target, uint16 skill_lv, t_tick tick, int32& flag) const {
	map_session_data *sd = BL_CAST(BL_PC, src);
	if (sd) {
		// Prevent vending of GMs with unnecessary Level to trade/drop. [Skotlex]
		if (!pc_can_give_items(sd))
			clif_skill_fail(*sd, MC_VENDING);
		else {
			int32 i = 0;
			sd->state.prevend = 1;
			sd->state.workinprogress = WIP_DISABLE_ALL;
			sd->vend_skill_lv = skill_lv;
			ARR_FIND(0, MAX_CART, i, sd->cart.u.items_cart[i].nameid && sd->cart.u.items_cart[i].id == 0);
			if (i < MAX_CART) {
				// Save the cart before opening the vending UI
				sd->state.pending_vending_ui = true;
				intif_storage_save(sd, &sd->cart);
			}
			// [RomuloSM]: Extended Vending
			else if( battle_config.extended_vending_enable ) {
				std::shared_ptr<item_data> item;
				t_itemid defItem = 0;
				char output[1024];
				int c = 0, d = 0;
				sd->extended_vend.level = skill_lv;
				if (battle_config.item_zeny)
					d++;
				if (battle_config.item_cash)
					d++;

				c = d;
				for (const auto &entry : item_vend_db) {
					auto iv = entry.second;

					if( (item = item_db.find(iv->nameid)) != nullptr && item->nameid != battle_config.item_zeny && item->nameid != battle_config.item_cash ) {
						if( !defItem )
							defItem = iv->nameid;
						c++;
					}
				}

				if (c > 1)
					clif_vend(sd, sd->extended_vend.level);
				else {
					sd->state.prevend = 1;
					if (c) {
						item = item_db.find(battle_config.item_zeny);
						if( item == nullptr )
							item = item_db.find(battle_config.item_cash);
						if( item == nullptr )
							item = item_db.find(defItem);
						sd->extended_vend.nameid = item != nullptr ? item->nameid : 0;
						sprintf(output, msg_txt(sd,1755), itemdb_ename(sd->extended_vend.nameid));
						clif_messagecolor(sd, color_table[COLOR_CYAN], output, false, SELF);
						clif_openvendingreq(*sd, 2 + sd->extended_vend.level);
					}
					else {
						sd->extended_vend.nameid = 0;
						// Instantly open the vending UI
						sd->state.pending_vending_ui = false;
						clif_openvendingreq(*sd, 2 + sd->extended_vend.level);
					}
				}
			}
			else {
				// Instantly open the vending UI
				sd->state.pending_vending_ui = false;
				clif_openvendingreq(*sd, 2 + skill_lv);
			}
		}
	}
}
