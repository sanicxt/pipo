# Only applies if minify is turned on. The Lynx AAR ships its own consumer
# rules; our modules are found by class and their methods by reflection.
-keep class com.sanic.pipo.Pipo*Module { *; }
-keepclassmembers class * {
    @com.lynx.jsbridge.LynxMethod <methods>;
}
