// Preset Toast XML payloads, mirroring the Toast++ demo sample list.
// Kept in-code (no plain-text data files ship with the exe).
#include "toast_presets.h"

namespace cea {
namespace {
struct Preset { const char* name; const char* xml; };
const Preset kPresets[] = {
  {"Alarm.xml",
   "<toast launch=\"action=viewAlarm&amp;alarmId=3\" scenario=\"alarm\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Time to wake up!</text>\n"
   "<text>To prove you're awake, select which of the following fruits is yellow...</text>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<input id=\"answer\" type=\"selection\" defaultInput=\"wrongDefault\">\n"
   "<selection id=\"wrong\" content=\"Orange\"/>\n"
   "<selection id=\"wrongDefault\" content=\"Blueberry\"/>\n"
   "<selection id=\"right\" content=\"Banana\"/>\n"
   "<selection id=\"wrong\" content=\"Avacado\"/>\n"
   "<selection id=\"wrong\" content=\"Cherry\"/>\n"
   "</input>\n"
   "<action arguments=\"snooze\" content=\"Snooze\"/>\n"
   "<action arguments=\"dismiss\" content=\"Dismiss\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"Basic.xml",
   "<toast>\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Hello World</text>\n"
   "<text>This is a simple toast message</text>\n"
   "</binding>\n"
   "</visual>\n"
   "</toast>",
  },
  {"BreakingNews.xml",
   "<toast launch=\"action=viewStory&amp;storyId=92187\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Tortoise beats rabbit in epic race</text>\n"
   "<text>In a surprising turn of events, Rockstar Rabbit took a nasty crash, allowing Thomas the Tortoise to win the race.</text>\n"
   "<text placement=\"attribution\">The Animal Times</text>\n"
   "</binding>\n"
   "</visual>\n"
   "</toast>",
  },
  {"EventInvite.xml",
   "<toast launch=\"action=viewEvent&amp;eventId=63851\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Surface Launch Party</text>\n"
   "<text>Studio S / Ballroom</text>\n"
   "<text>4:00 PM, 10 / 26 / 2015</text>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<input id=\"status\" type=\"selection\" defaultInput=\"yes\">\n"
   "<selection id=\"yes\" content=\"Going\"/>\n"
   "<selection id=\"maybe\" content=\"Maybe\"/>\n"
   "<selection id=\"no\" content=\"Decline\"/>\n"
   "</input>\n"
   "<action arguments=\"action= rsvpEvent&amp;eventId=63851\" content=\"RSVP\"/>\n"
   "<action arguments=\"dismiss\" content=\"Dismiss\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"FriendRequest.xml",
   "<toast launch=\"action=viewFriendRequest&amp;userId=49183\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Matt sent you a friend request</text>\n"
   "<text>Hey, wanna dress up as wizards and ride around on our hoverboards together?</text>\n"
   "<image placement=\"appLogoOverride\" hint-crop=\"circle\" src=\"file://%EXEPATH%\\64.jpg\"/>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<action content=\"Accept\" arguments=\"action=acceptFriendRequest&amp;userId=49183\"/>\n"
   "<action content=\"Decline\" arguments=\"action=declineFriendRequest&amp;userId=49183\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"IncomingCall.xml",
   "<toast launch=\"action=answer&amp;callId=938163\" scenario=\"incomingCall\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Andrew Bares</text>\n"
   "<text>Incoming Call - Mobile</text>\n"
   "<image hint-crop=\"circle\" src=\"file://%EXEPATH%\\100.jpg\"/>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<action content=\"Text reply\" imageUri=\"file://%EXEPATH%\\message.png\" arguments=\"action=textReply&amp;callId=938163\"/>\n"
   "<action content=\"Reminder\"  imageUri=\"file://%EXEPATH%\\reminder.png\" arguments=\"action=reminder&amp;callId=938163\"/>\n"
   "<action content=\"Ignore\" imageUri=\"file://%EXEPATH%\\cancel.png\" arguments=\"action=ignore&amp;callId=938163\"/>\n"
   "<action content=\"Answer\"  imageUri=\"file://%EXEPATH%\\telephone.png\" arguments=\"action=answer&amp;callId=938163\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"Messaging.xml",
   "<toast launch=\"action=openThread&amp;threadId=92187\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text hint-maxLines=\"1\">Jill Bender</text>\n"
   "<text>Check out where we camped last weekend!It was incredible, wish you could have come on the backpacking trip!</text>\n"
   "<image placement=\"appLogoOverride\" hint-crop=\"circle\" src=\"file://%EXEPATH%\\65.jpg\"/>\n"
   "<image placement=\"hero\" src=\"file://%EXEPATH%\\180.jpg\"/>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<input id=\"textBox\" type=\"text\" placeHolderContent=\"reply\"/>\n"
   "<action content=\"Send\" imageUri=\"file://%EXEPATH%\\send.png\" hint-inputId=\"textBox\" arguments=\"action=reply&amp;threadId=92187\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"ProgressBar.xml",
   "<toast launch=\"action=viewDownload&amp;downloadId=9438108\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Downloading this week's new music...</text>\n"
   "<progress title=\"Katy Perry\" value=\"0.35\" valueStringOverride=\"3/15 songs\" status=\"Downloading...\"/>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<action arguments=\"action=pauseDownload&amp;downloadId=9438108\" content=\"Pause\"/>\n"
   "<action arguments=\"action=cancelDownload&amp;downloadId=9438108\" content=\"Cancel\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"PhotoTagged.xml",
   "<toast launch=\"action=viewPhoto&amp;photoId=92187\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<image placement=\"appLogoOverride\" hint-crop=\"circle\" src=\"file://%EXEPATH%\\66.jpg\"/>\n"
   "<text>Adam Wilson tagged you in a photo</text>\n"
   "<text>On top of McClellan Butte - with Andrew Bares</text>\n"
   "<image src=\"file://%EXEPATH%\\202.jpg\"/>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<action content=\"Like\" arguments=\"likePhoto&amp;photoId=92187\"/>\n"
   "<action content=\"Comment\" arguments=\"action=commentPhoto&amp;photoId=92187\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"Reminder.xml",
   "<toast launch=\"action=viewEvent&amp;eventId=1983\" scenario=\"reminder\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<text>Adaptive Tiles Meeting</text>\n"
   "<text>Conf Room 2001 / Building 135</text >\n"
   "<text>10:00 AM - 10:30 AM</text>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<input id=\"snoozeTime\" type=\"selection\" defaultInput=\"15\">\n"
   "<selection id=\"1\" content=\"1 minute\"/>\n"
   "<selection id=\"15\" content=\"15 minutes\"/>\n"
   "<selection id=\"60\" content=\"1 hour\"/>\n"
   "<selection id=\"240\" content=\"4 hours\"/>\n"
   "<selection id=\"144\" content=\"1 day\"/>\n"
   "</input>\n"
   "<action arguments=\"snooze\" hint-inputId=\"snoozeTime\" content=\"Snooze\"/>\n"
   "<action arguments=\"dismiss\" content=\"Dismiss\"/>\n"
   "</actions>\n"
   "</toast>",
  },
  {"Restaurant.xml",
   "<toast launch=\"action=viewRestaurant&amp;restaurantId=92187\">\n"
   "<visual>\n"
   "<binding template=\"ToastGeneric\">\n"
   "<image placement=\"hero\" src=\"file://%EXEPATH%\\Food1.jpg\"/>\n"
   "<text hint-maxLines=\"1\">New suggested restaurant</text>\n"
   "<text>There's a popular chinese restaurant near you that we think you'd like!</text>\n"
   "<image src=\"file://%EXEPATH%\\RestaurantMap.jpg\"/>\n"
   "<group>\n"
   "<subgroup>\n"
   "<text hint-style=\"body\">Pho Licious</text>\n"
   "<text hint-style=\"captionSubtle\">4.6 stars</text>\n"
   "</subgroup>\n"
   "<subgroup hint-textStacking=\"bottom\">\n"
   "<text hint-style=\"captionSubtle\" hint-wrap=\"true\" hint-align=\"right\">4018 148th Ave NE, Redmond, WA 98052</text>\n"
   "</subgroup>\n"
   "</group>\n"
   "</binding>\n"
   "</visual>\n"
   "<actions>\n"
   "<action content=\"Map\" arguments=\"bingmaps:?q=4018 148th Ave NE, Redmond, WA 98052\" activationType=\"protocol\"/>\n"
   "<action content=\"Reviews\" arguments=\"action=viewRestaurantReviews&amp;restaurantId=92187\"/>\n"
   "</actions>\n"
   "</toast>",
  },
};
}  // namespace

unsigned int ToastPresetCount() {
  return static_cast<unsigned int>(sizeof(kPresets) / sizeof(kPresets[0]));
}

const char* ToastPresetName(unsigned int index) {
  return index < ToastPresetCount() ? kPresets[index].name : "";
}

const char* ToastPresetXml(unsigned int index) {
  return index < ToastPresetCount() ? kPresets[index].xml : "";
}

}  // namespace cea
