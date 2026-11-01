#pragma once

#include "Core.h"
#include "Log.h"
#include "Helper/json.h"
#include "IString.h"
#include <map>
#include <mutex>

namespace Immortal
{

class Translator
{
public:
    Translator() :
	    words{}
    {

    }

	Translator(const String &path) :
	    words{}
    {
		AddLanguageSettingsImpl(path);
    }

    const String &TranslateImpl(const String &key)
    {
		std::lock_guard lock{ wordsMutex };
		const auto &it = words.find(key);
        if (it == words.end())
        {
			words[key] = key;
			return words[key];
        }     

        return it->second;
    }

protected:
    void AddLanguageSettingsImpl(const String &path)
    {
        try
        {
			auto json = JSON::Parse(path.GetWString());
			auto &map = json["settings"]["map"];
			std::lock_guard lock{ wordsMutex };

			for (decltype(json)::iterator it = map.begin(); it != map.end(); ++it)
			{
				words[String{ it.key(), StringEncoding::UTF8 }] =
					String{ it.value().get<std::string>(), StringEncoding::UTF8 };
			}
        }
        catch (const std::exception &e)
        {
			LOG::ERR("Failed to load language settings - `{}`", path.c_str());
        }
    }

public:
    static const String &Translate(const String &key)
    {
		return This.TranslateImpl(key);
    }

    static void AddLanguageSettings(const String &path)
    {
		This.AddLanguageSettingsImpl(path);
    }

    static const std::map<String, String> GetWords()
    {
		std::lock_guard lock{ This.wordsMutex };
		return This.words;
    }

protected:
    std::map<String, String> words;




    std::mutex wordsMutex;

    static Translator This;
};

}
