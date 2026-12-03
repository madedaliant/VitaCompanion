# MuppetNoob's VitaCompanion
## What's This?
This is my very first piece of PS Vita homebrew app named VitaCompanion. This is a simple utility app that allows you to write and read some app names and their compatibility.\
I know, it's boring stuffs, take it as a "baby's first step". I made this app for a college assignment, I don't want to make _something super boring and generic_ thus PS Vita homebrew thing it is! That'll catch some attention :P

## Features and Things and Stuffs
- Applications List
- Add Application
- Compatibility Records

## Limitations...
- You still had to input the app data and compatibility result manually
- The recorded data is stored locally, no online database (yet maybe)

## Installing it!
- Download the .vpk file from the [release section](https://github.com/madedaliant/VitaCompanion/releases)
    - Or you can build it yourself! (See instructions below)
- Transfer it to your PS Vita with [VitaShell](https://github.com/theofficialflow/vitashell)
- Open the .vpk file from your Vita with VitaShell and install it
- Done! Now try it out!

## How to Build it?
- Get yourself [VitaSDK](https://vitasdk.org/), [CMake](https://cmake.org/), and [MinGW](https://www.mingw-w64.org/) installed
- Run these commands on your Powershell to make sure it installed correctly:
```
arm-vita-eabi-gcc --version
cmake --version
```
- Clone this repo and go to its directory (still in Powershell)
- Build it with this command!
```
cmake --build build
```
- If successful, you can find the fresh .vpk file on the build folder!

## Contributing?
Feel free to modify and contribute by branching this repo, it's open source!\
You wanna help or has suggestions for this specific repo? Open an [issue thing](https://github.com/madedaliant/VitaCompanion/issues) and let's have a bit of chit-chat!
